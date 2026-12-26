// The parts of the API, the same in every language. A name belongs where its
// C++ namesake is declared.

const byFile = {
  Files: ["odr", "file", "filesystem", "archive", "text"],
  HTML: ["html", "http_server"],
  Documents: ["document", "definitions"],
  Elements: [
    "document_element",
    "sheet_position",
    "table_dimension",
    "table_position",
  ],
  Styles: ["style", "quantity", "font"],
  PDF: ["pdf"],
  "Errors and logging": ["exceptions", "error_code", "logger"],
};

// what C++ has no type of the same name for
const byName = [
  [
    /^Html|^Http|^Host|^(View|Rendered|ExternalResource|ReadingPosition|SheetCut|PageCapabilities)$/,
    "HTML",
  ],
  [/^Edit|^Inserted|^Content$/, "Documents"],
  [/^Slide|^ListElement$|^TableAddress$/, "Elements"],
  [/^Directional|^CellStyle$|^TextBoxPlacement$|^Stroke$/, "Styles"],
  [/Error$|Exception$|^SourceLocation$|^LogSink$/, "Errors and logging"],
  [
    /^(Odr|PlainText|TextTranslator|Capabilities|Detection|FileTypeInfo|OpenOptions|EnumTables)$|NativeResource$/,
    "Files",
  ],
];

const groups = Object.keys(byFile);

// what a rendered page offers, which has no namesakes elsewhere
const inPage = [
  [
    /^(OdrAnnotation|Annotation|Markup|Ink|Stamp$|KeptPage$|BlankPage$|OtherPdf$)/,
    "PDF",
  ],
  [
    /^(EditHost|EditOperation|ElementPoint|TextOffset)$|Message$|^Peer$|^SelectionRange$|Selection$/,
    "Working together",
  ],
  [
    /^(OdrEditing|Edit|Format|Toggle|SelectionStyle|TextPlacement|Alignment|List|SheetOptions|Drawing|Pen|CellsStale|ElementId|PasteRequest)|^(Insert|Remove|Move).*Request$/,
    "Editing",
  ],
  [/^(OdrSheet|CellPosition|PinnedCell)$/, "Sheets"],
  [
    /^(OdrReadAloud|ReadAloudOptions|Utterance|CurrentUtterance)$/,
    "Reading aloud",
  ],
  [/^(OdrPagination|Paginat|OdrPresentation|Presentation)/, "Pages and slides"],
  [/^/, "The page"],
];

/** The groups of the reference of @p language, in the order of its menu. */
export const groupsOf = (language) =>
  language === "page"
    ? [
        "The page",
        "Pages and slides",
        "Sheets",
        "Editing",
        "Working together",
        "PDF",
        "Reading aloud",
      ]
    : groups;

export function groupOf(language, file, name) {
  if (language === "page")
    return inPage.find(([pattern]) => pattern.test(name))[1];
  if (name.startsWith("Pdf")) return "PDF";
  const header = file?.replace(/\.hpp$/, "");
  return (
    groups.find((group) => byFile[group].includes(header)) ??
    byName.find(([pattern]) => pattern.test(name))?.[1]
  );
}
