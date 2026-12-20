import com.sun.source.doctree.DeprecatedTree;
import com.sun.source.doctree.DocCommentTree;
import com.sun.source.doctree.DocTree;
import com.sun.source.doctree.EntityTree;
import com.sun.source.doctree.LinkTree;
import com.sun.source.doctree.LiteralTree;
import com.sun.source.doctree.ParamTree;
import com.sun.source.doctree.ReferenceTree;
import com.sun.source.doctree.ReturnTree;
import com.sun.source.doctree.SeeTree;
import com.sun.source.doctree.StartElementTree;
import com.sun.source.doctree.TextTree;
import com.sun.source.doctree.ThrowsTree;
import com.sun.source.util.DocTreePath;
import com.sun.source.util.TreePath;
import java.io.IOException;
import java.io.PrintWriter;
import java.io.UncheckedIOException;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import javax.lang.model.SourceVersion;
import javax.lang.model.element.Element;
import javax.lang.model.element.ElementKind;
import javax.lang.model.element.ExecutableElement;
import javax.lang.model.element.Modifier;
import javax.lang.model.element.TypeElement;
import javax.lang.model.element.VariableElement;
import javax.lang.model.type.ArrayType;
import javax.lang.model.type.DeclaredType;
import javax.lang.model.type.TypeKind;
import javax.lang.model.type.TypeMirror;
import javax.lang.model.util.ElementFilter;
import javax.lang.model.util.Elements;
import jdk.javadoc.doclet.Doclet;
import jdk.javadoc.doclet.DocletEnvironment;
import jdk.javadoc.doclet.Reporter;

/** Prints the public API as the JSON that api-pages.mjs reads. */
public final class ApiDoclet implements Doclet {
  private DocletEnvironment environment;

  @Override
  public void init(java.util.Locale locale, Reporter reporter) {}

  @Override
  public String getName() {
    return "api";
  }

  @Override
  public Set<? extends Option> getSupportedOptions() {
    return Set.of();
  }

  @Override
  public SourceVersion getSupportedSourceVersion() {
    return SourceVersion.latest();
  }

  @Override
  public boolean run(DocletEnvironment environment) {
    this.environment = environment;
    List<Object> pages = new ArrayList<>();
    for (TypeElement type : ElementFilter.typesIn(environment.getIncludedElements())) {
      if (type.getEnclosingElement().getKind() == ElementKind.PACKAGE && isPublic(type)) {
        pages.add(Map.of("items", List.of(type(type))));
      }
    }
    try (PrintWriter out = new PrintWriter(System.getenv("ODR_API_OUTPUT"), "UTF-8")) {
      StringBuilder json = new StringBuilder();
      print(Map.of("pages", pages), json);
      out.println(json);
    } catch (IOException e) {
      throw new UncheckedIOException(e);
    }
    return true;
  }

  private static boolean isPublic(Element element) {
    return element.getModifiers().contains(Modifier.PUBLIC);
  }

  private static String id(Element element) {
    // no parentheses, which would end a markdown link
    return element instanceof TypeElement
        ? element.toString()
        : (element.getEnclosingElement() + "#" + element).replaceAll("[()]", "|");
  }

  private Map<String, Object> type(TypeElement type) {
    String kind = type.getKind().name().toLowerCase().replace("annotation_type", "annotation");
    String name = type.getSimpleName().toString();
    Map<String, Object> item = item(type, name, kind);
    StringBuilder modifiers = new StringBuilder();
    if (!type.getKind().isInterface() && type.getKind() != ElementKind.ENUM) {
      for (Modifier modifier : type.getModifiers()) {
        if (modifier == Modifier.ABSTRACT || modifier == Modifier.FINAL) {
          modifiers.append(modifier).append(' ');
        }
      }
    }
    item.put("signature", Map.of("pre", List.of(modifiers + kind + " " + name)));

    List<Object> bases = new ArrayList<>();
    for (TypeMirror base : environment.getTypeUtils().directSupertypes(type.asType())) {
      Element element = environment.getTypeUtils().asElement(base);
      if (isPublic(element) && !element.toString().matches("java\\.lang\\.(Object|Enum|Record)")) {
        bases.add(List.of(element.getSimpleName().toString(), id(element)));
      }
    }
    item.put("bases", bases);

    List<Object> values = new ArrayList<>();
    List<Object> members = new ArrayList<>();
    for (Element element : type.getEnclosedElements()) {
      if (element.getKind() == ElementKind.ENUM_CONSTANT) {
        values.add(item(element, element.getSimpleName().toString(), "value"));
        continue;
      }
      // `values` and `valueOf` of an enum, or the constructor of an abstract class
      boolean generated =
          environment.getElementUtils().getOrigin(element) != Elements.Origin.EXPLICIT
              && !(element.getKind() == ElementKind.CONSTRUCTOR
                  && !type.getModifiers().contains(Modifier.ABSTRACT));
      boolean inInterface = type.getKind().isInterface();
      if (generated || !(isPublic(element) || inInterface)) {
        continue;
      }
      if (element instanceof TypeElement nested) {
        Map<String, Object> member = type(nested);
        member.put("section", "Types");
        members.add(member);
      } else if (element instanceof ExecutableElement method) {
        members.add(method(method, name));
      } else if (element instanceof VariableElement field) {
        members.add(field(field));
      }
    }
    item.put("values", values);
    item.put("members", members);
    return item;
  }

  private Map<String, Object> item(Element element, String name, String kind) {
    Map<String, Object> item = new LinkedHashMap<>();
    item.put("id", id(element));
    item.put("name", name);
    item.put("kind", kind);
    item.put("doc", doc(element));
    return item;
  }

  private static String modifiers(Element element) {
    StringBuilder result = new StringBuilder();
    for (Modifier modifier : element.getModifiers()) {
      if (Set.of(Modifier.STATIC, Modifier.FINAL, Modifier.ABSTRACT).contains(modifier)
          && !element.getEnclosingElement().getKind().isInterface()) {
        result.append(modifier).append(' ');
      }
    }
    return result.toString();
  }

  private Map<String, Object> method(ExecutableElement method, String owner) {
    boolean constructor = method.getKind() == ElementKind.CONSTRUCTOR;
    boolean isStatic = method.getModifiers().contains(Modifier.STATIC);
    String name = constructor ? owner : method.getSimpleName().toString();
    Map<String, Object> item = item(method, name, "function");
    item.put(
        "section", constructor ? "Constructors" : isStatic ? "Static methods" : "Methods");
    List<Object> pre = new ArrayList<>();
    pre.add(modifiers(method));
    if (!constructor) {
      tokens(method.getReturnType(), pre);
      pre.add(" ");
    }
    pre.add(name);
    List<Object> params = new ArrayList<>();
    for (VariableElement parameter : method.getParameters()) {
      List<Object> tokens = new ArrayList<>();
      tokens(parameter.asType(), tokens);
      tokens.add(" " + parameter.getSimpleName());
      params.add(tokens);
    }
    List<Object> post = new ArrayList<>();
    for (TypeMirror thrown : method.getThrownTypes()) {
      post.add(post.isEmpty() ? " throws " : ", ");
      tokens(thrown, post);
    }
    item.put("signature", Map.of("pre", pre, "params", params, "post", post));
    return item;
  }

  private Map<String, Object> field(VariableElement field) {
    boolean constant = field.getModifiers().contains(Modifier.STATIC);
    Map<String, Object> item = item(field, field.getSimpleName().toString(), "field");
    item.put("section", constant ? "Constants" : "Fields");
    List<Object> pre = new ArrayList<>();
    pre.add(modifiers(field));
    tokens(field.asType(), pre);
    pre.add(" " + field.getSimpleName());
    if (field.getConstantValue() != null) {
      pre.add(" = " + environment.getElementUtils().getConstantExpression(field.getConstantValue()));
    }
    item.put("signature", Map.of("pre", pre));
    return item;
  }

  private void tokens(TypeMirror type, List<Object> out) {
    if (type.getKind() == TypeKind.ARRAY) {
      tokens(((ArrayType) type).getComponentType(), out);
      out.add("[]");
    } else if (type instanceof DeclaredType declared) {
      Element element = declared.asElement();
      String name = element.getSimpleName().toString();
      if (element.getEnclosingElement() instanceof TypeElement outer) {
        name = outer.getSimpleName() + "." + name;
      }
      out.add(List.of(name, id(element)));
      String separator = "<";
      for (TypeMirror argument : declared.getTypeArguments()) {
        out.add(separator);
        tokens(argument, out);
        separator = ", ";
      }
      if (!declared.getTypeArguments().isEmpty()) {
        out.add(">");
      }
    } else {
      out.add(type.toString());
    }
  }

  private String doc(Element element) {
    DocCommentTree comment = environment.getDocTrees().getDocCommentTree(element);
    if (comment == null) {
      return "";
    }
    TreePath path = environment.getDocTrees().getPath(element);
    StringBuilder out = new StringBuilder();
    markdown(comment.getFullBody(), path, comment, out);
    out.append("\n\n");
    for (DocTree tag : comment.getBlockTags()) {
      out.append("- ");
      switch (tag) {
        case ParamTree t -> {
          out.append('`').append(t.getName()).append("`: ");
          markdown(t.getDescription(), path, comment, out);
        }
        case ReturnTree t -> {
          out.append("Returns ");
          markdown(t.getDescription(), path, comment, out);
        }
        case ThrowsTree t -> {
          out.append("Throws ");
          reference(t.getExceptionName(), "", path, comment, out);
          out.append(' ');
          markdown(t.getDescription(), path, comment, out);
        }
        case SeeTree t -> {
          out.append("See ");
          markdown(t.getReference(), path, comment, out);
        }
        case DeprecatedTree t -> {
          out.append("Deprecated: ");
          markdown(t.getBody(), path, comment, out);
        }
        default -> throw new IllegalStateException("no text for " + tag);
      }
      out.append('\n');
    }
    return out.toString().strip();
  }

  private void markdown(
      List<? extends DocTree> trees, TreePath path, DocCommentTree comment, StringBuilder out) {
    for (DocTree tree : trees) {
      switch (tree) {
        case TextTree t ->
            out.append(t.getBody().replaceAll("([\\\\`*_\\[\\]<>])", "\\\\$1").replaceAll("\\s*\n\\s*", "\n"));
        case EntityTree t -> out.append(t);
        case LiteralTree t -> {
          String quote = t.getKind() == DocTree.Kind.CODE ? "`" : "";
          out.append(quote).append(t.getBody().getBody().strip().replaceAll("\\s+", " ")).append(quote);
        }
        case LinkTree t -> {
          StringBuilder label = new StringBuilder();
          markdown(t.getLabel(), path, comment, label);
          reference(t.getReference(), label.toString(), path, comment, out);
        }
        case ReferenceTree t -> reference(t, "", path, comment, out);
        case StartElementTree t -> out.append(markup(t.getName().toString(), true));
        case com.sun.source.doctree.EndElementTree t ->
            out.append(markup(t.getName().toString(), false));
        default -> throw new IllegalStateException("no text for " + tree);
      }
    }
  }

  private static String markup(String name, boolean start) {
    return switch (name) {
      case "p" -> start ? "\n\n" : "";
      case "em", "i" -> "*";
      case "strong", "b" -> "**";
      case "code" -> "`";
      case "ul" -> "\n";
      case "li" -> start ? "\n- " : "";
      default -> throw new IllegalStateException("no markdown for <" + name + ">");
    };
  }

  private void reference(
      ReferenceTree tree, String label, TreePath path, DocCommentTree comment, StringBuilder out) {
    String text = label.isEmpty()
        ? "`" + tree.getSignature().replaceFirst("^#", "").replace('#', '.') + "`"
        : label;
    Element target =
        environment.getDocTrees().getElement(DocTreePath.getPath(path, comment, tree));
    // what is not in the reference, such as the standard library, is only named
    boolean ours = target != null && id(target).startsWith("app.opendocument.");
    for (Element e = target; ours && e.getKind() != ElementKind.PACKAGE; e = e.getEnclosingElement()) {
      ours = isPublic(e) || e.getKind() == ElementKind.ENUM_CONSTANT;
    }
    out.append(ours ? "[" + text + "](ref:" + id(target) + ")" : text);
  }

  private static void print(Object value, StringBuilder out) {
    if (value instanceof Map<?, ?> map) {
      String separator = "{";
      for (Map.Entry<?, ?> entry : map.entrySet()) {
        out.append(separator);
        print(entry.getKey(), out);
        out.append(':');
        print(entry.getValue(), out);
        separator = ",";
      }
      out.append(map.isEmpty() ? "{}" : "}");
    } else if (value instanceof List<?> list) {
      String separator = "[";
      for (Object entry : list) {
        out.append(separator);
        print(entry, out);
        separator = ",";
      }
      out.append(list.isEmpty() ? "[]" : "]");
    } else {
      out.append('"');
      for (char c : value.toString().toCharArray()) {
        if (c == '"' || c == '\\') {
          out.append('\\').append(c);
        } else if (c < ' ') {
          out.append(String.format("\\u%04x", (int) c));
        } else {
          out.append(c);
        }
      }
      out.append('"');
    }
  }
}
