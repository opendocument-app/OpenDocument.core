import json
import gc
import pyodr
import pytest


def walk_text(element):
    """Collect the text content of an element subtree."""
    parts = []
    if element.type() == pyodr.ElementType.text:
        parts.append(element.as_text().content())
    for child in element.children():
        parts.extend(walk_text(child))
    return parts


def test_open_odt(odt_path):
    file = pyodr.open(str(odt_path))
    assert file.file_type() == pyodr.FileType.opendocument_text
    assert file.file_category() == pyodr.FileCategory.document
    assert file.is_document_file()

    document_file = file.as_document_file()
    assert document_file.document_type() == pyodr.DocumentType.text
    assert not document_file.password_encrypted()


def test_document_meta(odt_path):
    meta = pyodr.open(str(odt_path)).as_document_file().file_meta()
    assert meta.document_type == pyodr.DocumentType.text


def test_element_tree(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    assert document.document_type() == pyodr.DocumentType.text
    assert document.file_type() == pyodr.FileType.opendocument_text

    root = document.root_element()
    assert root
    assert root.type() == pyodr.ElementType.root

    children = list(root.children())
    paragraphs = [
        child for child in children if child.type() == pyodr.ElementType.paragraph
    ]
    assert len(paragraphs) == 2

    text = walk_text(root)
    assert "Hello from pyodr!" in text
    assert "Second paragraph" in text


def test_element_navigation(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    root = document.root_element()

    first = root.first_child()
    assert first
    assert first.parent() == root
    second = first.next_sibling()
    assert second
    assert second.previous_sibling() == first


def test_failed_cast_is_falsy(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    paragraph = next(
        child
        for child in document.root_element()
        if child.type() == pyodr.ElementType.paragraph
    )

    assert paragraph.as_paragraph()
    # the wrong cast has to come back falsy, not as a valid-looking handle
    assert not paragraph.as_slide()


def test_children_outlive_the_document(odt_path):
    def collect():
        document = pyodr.open(str(odt_path)).as_document_file().document()
        return list(document.root_element())

    # the document is only reachable through the elements by now
    assert [child.type() for child in collect()]


def test_text_root(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    root = document.root_element().as_text_root()
    assert root
    layout = root.page_layout()
    assert isinstance(layout, pyodr.PageLayout)


def test_document_filesystem(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    filesystem = document.as_filesystem()
    assert filesystem.is_file("/content.xml")


def test_list_markers(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()

    lists = [
        child
        for child in document.root_element().children()
        if child.type() == pyodr.ElementType.list
    ]
    assert len(lists) == 2

    bullets, numbers = (element.as_list() for element in lists)
    assert bullets.list_type() == pyodr.ListType.unordered
    assert numbers.list_type() == pyodr.ListType.ordered

    def items(element):
        return [child.as_list_item() for child in element.children()]

    assert [item.marker() for item in items(lists[0])] == ["•"]
    assert [item.number() for item in items(lists[0])] == [None]

    assert [item.marker() for item in items(lists[1])] == ["1.", "2."]
    assert [item.number() for item in items(lists[1])] == [1, 2]


def test_paragraph_markers(outline_odt_path):
    document = pyodr.open(str(outline_odt_path)).as_document_file().document()

    paragraphs = [
        child.as_paragraph()
        for child in document.root_element().children()
        if child.type() == pyodr.ElementType.paragraph
    ]
    # a heading has its number in the outline, any other paragraph none
    assert [paragraph.marker() for paragraph in paragraphs] == ["1", "1.1", ""]


def test_a_password_is_kept_until_it_is_removed(odt_path, tmp_path):
    path = str(tmp_path / "saved.odt")
    pyodr.open(str(odt_path)).as_document_file().document().save(path, "secret")
    encrypted = pyodr.open(path)
    assert encrypted.password_encrypted()

    decrypted = encrypted.decrypt("secret").as_document_file().document()
    assert not decrypted.is_savable()
    decrypted.remove_password()
    decrypted.save(path)
    assert not pyodr.open(path).password_encrypted()


def test_an_empty_password_is_refused(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    with pytest.raises(ValueError):
        document.save(str(tmp_path / "saved.odt"), "")


def test_save_to_memory_round_trips(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    assert document.is_savable()

    saved = document.save_to_memory()
    assert isinstance(saved, bytes)
    assert saved[:2] == b"PK"

    path = tmp_path / "from_memory.odt"
    path.write_bytes(saved)
    reloaded = pyodr.open(str(path)).as_document_file().document()
    assert walk_text(reloaded.root_element()) == walk_text(document.root_element())


def test_save_to_memory_carries_an_edit(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()

    run = document.root_element().first_child().first_child()
    diff = json.dumps(
        {
            "version": 3,
            "ops": [
                {
                    "op": "setText",
                    "id": run.identifier(),
                    "from": run.as_text().content(),
                    "text": "edited in python",
                }
            ],
        }
    )
    document.edit(diff)

    path = tmp_path / "edited.odt"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()

    assert "edited in python" in walk_text(reloaded.root_element())


def test_structural_edits_build_a_document_in_process(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    body = document.root_element().first_child()
    first = body.as_paragraph()
    run = first.first_child().as_text()

    document.insert_text_before(run, "before ")
    document.insert_text_after(run, " after")

    added = document.insert_paragraph_after(first)
    document.append_text(added, "a new paragraph")

    path = tmp_path / "structural.odt"
    path.write_bytes(document.save_to_memory())
    text = walk_text(pyodr.open(str(path)).as_document_file().document().root_element())

    assert "before Hello from pyodr! after" in text
    assert "a new paragraph" in text


def test_remove_takes_the_element_out(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    run = document.root_element().first_child().first_child().as_text()

    document.remove(run)

    path = tmp_path / "removed.odt"
    path.write_bytes(document.save_to_memory())
    text = walk_text(pyodr.open(str(path)).as_document_file().document().root_element())

    assert "Hello from pyodr!" not in text
    assert "Second paragraph" in text


def test_split_and_merge_are_inverse(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    first = document.root_element().first_child().as_paragraph()
    run = first.first_child().as_text()

    document.split_paragraph(first, run)
    document.merge_paragraph_with_next(first)

    path = tmp_path / "split.odt"
    path.write_bytes(document.save_to_memory())
    text = walk_text(pyodr.open(str(path)).as_document_file().document().root_element())

    assert "Hello from pyodr!" in text


def test_a_table_goes_before_a_paragraph(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    first = document.root_element().first_child().as_paragraph()

    table = document.insert_table_before(first, 2, 3)
    assert table.dimensions().rows == 2
    with pytest.raises(ValueError):
        document.insert_table_before(first, 0, 1)
    table.insert_rows(1, 2)
    table.delete_columns(0, 1)
    assert table.dimensions().rows == 4
    assert table.dimensions().columns == 2
    with pytest.raises(IndexError):
        table.insert_columns(3, 1)

    path = tmp_path / "table.odt"
    path.write_bytes(document.save_to_memory())
    saved = pyodr.open(str(path)).as_document_file().document()
    assert saved.root_element().first_child().type() == pyodr.ElementType.table


def first_text(element):
    if element.type() == pyodr.ElementType.text:
        return element.as_text()
    for child in element.children():
        found = first_text(child)
        if found is not None:
            return found
    return None


def test_set_style_marks_a_run(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    run = first_text(document.root_element())

    style = pyodr.TextStyle()
    style.font_weight = pyodr.FontWeight.bold
    style.font_size = pyodr.Measure("14pt")
    style.background_color = pyodr.Color(0xFF, 0xFF, 0x00)
    run.set_style(style)

    path = tmp_path / "styled.odt"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    styled = first_text(reloaded.root_element()).style()

    assert styled.font_weight == pyodr.FontWeight.bold
    assert styled.font_size == pyodr.Measure("14pt")
    assert styled.background_color.rgb() == 0xFFFF00
    assert styled.font_style is None


def test_set_cell_style_fills_a_cell(ods_path, tmp_path):
    document = pyodr.open(str(ods_path)).as_document_file().document()
    sheet = next(iter(document.root_element().children())).as_sheet()

    cell_style = pyodr.TableCellStyle()
    cell_style.background_color = pyodr.Color(0xFF, 0xFF, 0x00)
    cell_style.horizontal_align = pyodr.HorizontalAlign.center
    text_style = pyodr.TextStyle()
    text_style.font_weight = pyodr.FontWeight.bold
    sheet.set_cell_style(0, 0, cell_style, text_style)

    path = tmp_path / "styled.ods"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    reloaded_sheet = next(iter(reloaded.root_element().children())).as_sheet()

    assert reloaded_sheet.cell_style(0, 0).background_color.rgb() == 0xFFFF00
    assert first_text(reloaded_sheet.cell(0, 0)).style().font_weight == (
        pyodr.FontWeight.bold
    )


def test_set_row_and_column_style_reach_past_the_cells(ods_path, tmp_path):
    document = pyodr.open(str(ods_path)).as_document_file().document()
    sheet = next(iter(document.root_element().children())).as_sheet()

    cell_style = pyodr.TableCellStyle()
    cell_style.background_color = pyodr.Color(0xFF, 0xFF, 0x00)
    sheet.set_row_style(40, cell_style, pyodr.TextStyle())
    sheet.set_column_style(30, cell_style, pyodr.TextStyle())

    path = tmp_path / "styled.ods"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    reloaded_sheet = next(iter(reloaded.root_element().children())).as_sheet()

    assert reloaded_sheet.cell_style(0, 40).background_color.rgb() == 0xFFFF00
    assert reloaded_sheet.cell_style(30, 90).background_color.rgb() == 0xFFFF00
    assert reloaded_sheet.cell_style(0, 41).background_color is None


def test_locale_is_the_language_of_the_default_style(ods_path, tmp_path):
    assert pyodr.open(str(ods_path)).as_document_file().document().locale() is None

    path = tmp_path / "german.fods"
    path.write_text(
        '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
        ' xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"'
        ' xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"'
        ' office:mimetype="application/vnd.oasis.opendocument.spreadsheet">'
        '<office:styles><style:default-style style:family="table-cell">'
        '<style:text-properties fo:language="de" fo:country="DE"/>'
        "</style:default-style></office:styles>"
        "<office:body><office:spreadsheet/></office:body></office:document>"
    )

    assert pyodr.open(str(path)).as_document_file().document().locale() == "de-DE"


def test_insert_and_delete_rows_move_the_cells(ods_path, tmp_path):
    document = pyodr.open(str(ods_path)).as_document_file().document()
    sheet = next(iter(document.root_element().children())).as_sheet()
    text = walk_text(sheet.cell(0, 0))
    assert text

    sheet.insert_rows(0, 2)

    path = tmp_path / "rows.ods"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    reloaded_sheet = next(iter(reloaded.root_element().children())).as_sheet()
    assert walk_text(reloaded_sheet.cell(0, 0)) == []
    assert walk_text(reloaded_sheet.cell(0, 2)) == text

    reloaded_sheet.delete_rows(0, 2)
    assert walk_text(reloaded_sheet.cell(0, 0)) == text


def test_insert_and_delete_columns_move_the_cells(ods_path, tmp_path):
    document = pyodr.open(str(ods_path)).as_document_file().document()
    sheet = next(iter(document.root_element().children())).as_sheet()
    text = walk_text(sheet.cell(0, 0))
    assert text

    sheet.insert_columns(0, 2)

    path = tmp_path / "columns.ods"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    reloaded_sheet = next(iter(reloaded.root_element().children())).as_sheet()
    assert walk_text(reloaded_sheet.cell(0, 0)) == []
    assert walk_text(reloaded_sheet.cell(2, 0)) == text

    reloaded_sheet.delete_columns(0, 2)
    assert walk_text(reloaded_sheet.cell(0, 0)) == text


def test_set_cell_style_refuses_what_no_engine_writes(ods_path):
    document = pyodr.open(str(ods_path)).as_document_file().document()
    sheet = next(iter(document.root_element().children())).as_sheet()

    cell_style = pyodr.TableCellStyle()
    cell_style.wrap_text = True
    with pytest.raises(pyodr.UnsupportedOperation):
        sheet.set_cell_style(0, 0, cell_style, pyodr.TextStyle())


def first_paragraph(element):
    if element.type() == pyodr.ElementType.paragraph:
        return element.as_paragraph()
    for child in element.children():
        found = first_paragraph(child)
        if found is not None:
            return found
    return None


def test_set_style_aligns_a_paragraph(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()

    style = pyodr.ParagraphStyle()
    style.text_align = pyodr.TextAlign.center
    style.margin.left = pyodr.Measure("0.5in")
    first_paragraph(document.root_element()).set_style(style)

    path = tmp_path / "aligned.odt"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()

    aligned = first_paragraph(reloaded.root_element()).style()
    assert aligned.text_align == pyodr.TextAlign.center
    assert aligned.margin.left == pyodr.Measure("0.5in")


def test_set_style_indents_the_first_line(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()

    style = pyodr.ParagraphStyle()
    style.text_indent = pyodr.Measure("-0.5in")
    first_paragraph(document.root_element()).set_style(style)

    path = tmp_path / "indented.odt"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()

    indented = first_paragraph(reloaded.root_element()).style()
    assert indented.text_indent == pyodr.Measure("-0.5in")


def test_set_paragraph_style_refuses_what_no_engine_writes(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()

    style = pyodr.ParagraphStyle()
    style.line_height = pyodr.Measure("12pt")
    with pytest.raises(pyodr.UnsupportedOperation):
        first_paragraph(document.root_element()).set_style(style)


def test_an_indented_paragraph_makes_an_indented_list(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    paragraph = first_paragraph(document.root_element())
    style = pyodr.ParagraphStyle()
    style.margin.left = pyodr.Measure("3cm")
    style.text_indent = pyodr.Measure("1cm")
    paragraph.set_style(style)

    paragraph.remove_indent()
    paragraph.remove_text_indent()
    assert paragraph.style().margin.left is None
    assert paragraph.style().text_indent is None

    paragraph.set_list(
        pyodr.ParagraphList(pyodr.ListType.ordered, 0).with_indent(pyodr.Measure("3cm"))
    )
    definition = paragraph.parent().parent().as_list().definition()
    assert str(definition.indent()) == "3cm"


def test_set_list_puts_a_paragraph_into_a_list_and_out(odt_path, tmp_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    paragraph = first_paragraph(document.root_element())
    assert paragraph.list() is None

    paragraph.set_list(pyodr.ParagraphList(pyodr.ListType.ordered, 0))
    listed = paragraph.list()
    assert listed.type() == pyodr.ListType.ordered
    assert listed.level() == 0
    assert listed.has_style()

    path = tmp_path / "listed.odt"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    item = reloaded.root_element().first_child().first_child()
    assert item.as_list_item().marker() == "1."

    count = item.as_list_item().count()
    assert count.counter()
    assert count.level() == 0
    assert count.definition().format() == pyodr.ListNumberFormat.decimal
    assert count.definition().label()
    assert count.definition().start() == 1
    assert count.restarts()
    assert count.above() == []
    definition = item.parent().as_list().definition()
    assert definition.style() == listed.style()
    assert definition.family() is None
    assert definition.can_restart()
    assert not definition.numbers_headings()
    assert listed != None  # noqa: E711
    assert definition.levels()[0].format() == pyodr.ListNumberFormat.decimal
    assert paragraph.list_start() == 1
    paragraph.set_list_start(4)
    assert paragraph.list_start() == 4
    with pytest.raises(ValueError):
        paragraph.set_list_start(0)

    assert paragraph.list_label() == pyodr.ListLabel.numbered(
        pyodr.ListNumberFormat.decimal
    )
    paragraph.set_list_label(
        pyodr.ListLabel.numbered(pyodr.ListNumberFormat.roman_lower)
    )
    assert paragraph.list_label().number_format() == (
        pyodr.ListNumberFormat.roman_lower
    )

    paragraph.remove_list()
    assert paragraph.list() is None
    assert paragraph.parent().as_list_item().count() is None


def test_create_document_makes_every_type_that_states_create():
    for file_type in pyodr.all_file_types():
        if not pyodr.capabilities_by_file_type(file_type).create:
            continue
        document = pyodr.create_document(file_type)
        assert document.file_type() == file_type
        assert document.is_editable()


def test_create_document_refuses_a_type_without_create():
    with pytest.raises(pyodr.UnsupportedFileTypeError):
        pyodr.create_document(pyodr.FileType.legacy_word_document)


def test_a_created_text_document_takes_an_edit(tmp_path):
    document = pyodr.create_document(pyodr.FileType.office_open_xml_document)
    paragraph = document.root_element().first_child().as_paragraph()

    document.append_text(paragraph, "written in python")

    path = tmp_path / "created.docx"
    path.write_bytes(document.save_to_memory())
    text = walk_text(pyodr.open(str(path)).as_document_file().document().root_element())

    assert text == ["written in python"]


def test_a_created_sheet_takes_an_edit(tmp_path):
    document = pyodr.create_document(pyodr.FileType.opendocument_spreadsheet)
    sheet = document.root_element().first_child().as_sheet()

    assert sheet.name() == "Sheet1"

    document.edit(
        '{"version":3,"ops":[{"op":"setCell","sheet":0,"column":1,"row":2,'
        '"from":{"type":"empty"},'
        '"value":{"type":"number","number":12.5,"text":"12.5"}}]}'
    )

    path = tmp_path / "created.ods"
    path.write_bytes(document.save_to_memory())
    reloaded = pyodr.open(str(path)).as_document_file().document()
    cell = reloaded.root_element().first_child().as_sheet().cell(1, 2)

    assert cell.value_type() == pyodr.ValueType.float_number
    assert walk_text(cell) == ["12.5"]


def children_of(element):
    return list(element.children())


def reopen(document, tmp_path, name):
    path = tmp_path / name
    path.write_bytes(document.save_to_memory())
    return pyodr.open(str(path)).as_document_file().document()


@pytest.mark.parametrize(
    "file_type,suffix",
    [
        (pyodr.FileType.opendocument_spreadsheet, "ods"),
        (pyodr.FileType.office_open_xml_workbook, "xlsx"),
    ],
)
def test_insert_sheet_names_and_places_it(file_type, suffix, tmp_path):
    document = pyodr.create_document(file_type).as_spreadsheet()

    front = document.insert_sheet(0, "Front")
    numbered = document.insert_sheet(2)

    assert front.name() == "Front"
    assert numbered.name() == "Sheet3"
    with pytest.raises(ValueError):
        document.insert_sheet(0, "front")
    reloaded = reopen(document, tmp_path, "sheets." + suffix)
    names = [child.as_sheet().name() for child in children_of(reloaded.root_element())]
    assert names == ["Front", "Sheet1", "Sheet3"]


@pytest.mark.parametrize(
    "file_type,suffix",
    [
        (pyodr.FileType.opendocument_presentation, "odp"),
        (pyodr.FileType.office_open_xml_presentation, "pptx"),
    ],
)
def test_a_slide_from_a_layout_and_a_text_box(file_type, suffix, tmp_path):
    document = pyodr.create_document(file_type).as_presentation()

    layouts = document.slide_layouts()
    assert [layout.name() for layout in layouts] == [
        "Title Slide",
        "Title and Content",
        "Section Header",
        "Two Content",
        "Title Only",
        "Blank",
    ]
    assert len(children_of(layouts[1])) == 2

    slide = document.insert_slide(1, 1)
    frames = children_of(slide)
    assert len(frames) == 2
    document.append_text(first_paragraph(frames[0]), "Agenda")

    box = document.insert_text_box(
        slide,
        pyodr.Measure("2cm"),
        pyodr.Measure("12cm"),
        pyodr.Measure("10cm"),
        pyodr.Measure("1.5cm"),
    )
    document.append_text(first_paragraph(box), "note")
    box.move_to(pyodr.Measure("3cm"), pyodr.Measure("12cm"))
    box.resize(pyodr.Measure("11cm"), pyodr.Measure("1.5cm"))
    with pytest.raises(ValueError):
        box.resize(pyodr.Measure("0cm"), pyodr.Measure("1cm"))
    with pytest.raises(ValueError):
        document.insert_text_box(
            slide,
            pyodr.Measure("2cm"),
            pyodr.Measure("12cm"),
            pyodr.Measure("0cm"),
            pyodr.Measure("1cm"),
        )
    with pytest.raises(IndexError):
        document.insert_slide(9, 0)
    one = pyodr.Measure("1cm")
    document.insert_image(slide, one, one, one, one, b"GIF89a", "image/gif")
    with pytest.raises(ValueError):
        document.insert_image(slide, one, one, one, one, b"<svg/>", "image/svg")
    stroke = document.insert_stroke(
        slide, [72, 72, 144, 90], pyodr.Color(255, 0, 0), pyodr.Measure("2pt")
    )
    assert stroke.as_frame().style().stroke_cap == pyodr.LineCap.round
    with pytest.raises(ValueError):
        document.insert_stroke(slide, [72], pyodr.Color(255, 0, 0), one)

    reloaded = reopen(document, tmp_path, "slides." + suffix)
    slides = children_of(reloaded.root_element())
    assert len(slides) == 2
    assert walk_text(slides[1]) == ["Agenda", "note"]
    assert len(children_of(slides[1])) == 5


@pytest.mark.parametrize(
    "file_type,suffix",
    [
        (pyodr.FileType.opendocument_spreadsheet, "ods"),
        (pyodr.FileType.office_open_xml_workbook, "xlsx"),
    ],
)
def test_move_and_remove_sheets(file_type, suffix, tmp_path):
    document = pyodr.create_document(file_type).as_spreadsheet()
    document.insert_sheet(1, "B")
    last = document.insert_sheet(2, "C")

    document.move_sheet(last, 0)
    document.remove(children_of(document.root_element())[1])
    with pytest.raises(IndexError):
        document.move_sheet(last, 2)

    reloaded = reopen(document, tmp_path, "moved." + suffix)
    names = [child.as_sheet().name() for child in children_of(reloaded.root_element())]
    assert names == ["C", "B"]

    stroke = document.insert_stroke(
        last, [72, 72, 144, 90], pyodr.Color(255, 0, 0), pyodr.Measure("2pt")
    )
    assert stroke.as_frame().style().stroke_cap == pyodr.LineCap.round

    document.remove(last)
    with pytest.raises(ValueError):
        document.remove(children_of(document.root_element())[0])


def test_a_stroke_in_a_text(tmp_path):
    document = pyodr.create_document(pyodr.FileType.office_open_xml_document)
    paragraph = children_of(document.root_element())[0].as_paragraph()
    stroke = document.insert_stroke(
        paragraph, [72, 72, 144, 90], pyodr.Color(255, 0, 0), pyodr.Measure("2pt")
    )
    assert stroke.style().stroke_cap == pyodr.LineCap.round
    assert stroke.anchor_type() == pyodr.AnchorType.at_paragraph


@pytest.mark.parametrize(
    "file_type,suffix",
    [
        (pyodr.FileType.opendocument_presentation, "odp"),
        (pyodr.FileType.office_open_xml_presentation, "pptx"),
    ],
)
def test_move_and_remove_slides(file_type, suffix, tmp_path):
    document = pyodr.create_document(file_type).as_presentation()
    blank = document.insert_slide(1, 5)
    document.insert_slide(2, 4)

    document.move_slide(blank, 0)
    document.remove(children_of(document.root_element())[1])
    with pytest.raises(IndexError):
        document.move_slide(blank, 2)

    reloaded = reopen(document, tmp_path, "moved." + suffix)
    slides = children_of(reloaded.root_element())
    assert [len(children_of(slide)) for slide in slides] == [0, 1]


def test_a_slide_layout_keeps_its_document_alive():
    layouts = (
        pyodr.create_document(pyodr.FileType.office_open_xml_presentation)
        .as_presentation()
        .slide_layouts()
    )
    gc.collect()
    assert layouts[0].name() == "Title Slide"
    assert len(children_of(layouts[0])) == 2


def test_a_handle_is_only_for_its_document_type():
    document = pyodr.create_document(pyodr.FileType.opendocument_text)

    text_document = document.as_text_document()
    assert isinstance(text_document, pyodr.Document)
    assert text_document.document_type() == pyodr.DocumentType.text
    with pytest.raises(pyodr.WrongDocumentTypeError):
        document.as_spreadsheet()
    with pytest.raises(pyodr.WrongDocumentTypeError):
        document.as_presentation()
    with pytest.raises(pyodr.WrongDocumentTypeError):
        document.as_drawing()
    assert not hasattr(document, "insert_sheet")
    assert not hasattr(document, "slide_layouts")


FLAT_DRAWING = (
    '<?xml version="1.0" encoding="UTF-8"?>'
    '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
    ' xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"'
    ' office:version="1.3"'
    ' office:mimetype="application/vnd.oasis.opendocument.graphics">'
    '<office:body><office:drawing><draw:page draw:name="p"/>'
    "</office:drawing></office:body></office:document>"
)


def test_a_text_box_on_a_drawing_page(tmp_path):
    path = tmp_path / "empty.fodg"
    path.write_text(FLAT_DRAWING)
    document = pyodr.open(str(path)).as_document_file().document().as_drawing()
    page = children_of(document.root_element())[0]

    box = document.insert_text_box(
        page,
        pyodr.Measure("2cm"),
        pyodr.Measure("2cm"),
        pyodr.Measure("10cm"),
        pyodr.Measure("1.5cm"),
    )
    document.append_text(first_paragraph(box), "note")

    reloaded = reopen(document, tmp_path, "drawn.fodg")
    assert walk_text(reloaded.root_element()) == ["note"]


FLAT_SPREADSHEET = (
    '<?xml version="1.0" encoding="UTF-8"?>'
    '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
    ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"'
    ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
    ' office:version="1.3"'
    ' office:mimetype="application/vnd.oasis.opendocument.spreadsheet">'
    '<office:body><office:spreadsheet><table:table table:name="s">'
    "<table:table-row>"
    '<table:table-cell office:value-type="float" office:value="1">'
    "<text:p>1</text:p></table:table-cell>"
    '<table:table-cell table:formula="of:=[.A1]*2"'
    ' office:value-type="float" office:value="2"><text:p>2</text:p>'
    "</table:table-cell>"
    '<table:table-cell table:formula="of:=[.C1]+1"/>'
    "</table:table-row></table:table>"
    "</office:spreadsheet></office:body></office:document>"
)


def test_recalculate_computes_the_stale_formulas(tmp_path):
    path = tmp_path / "formulas.fods"
    path.write_text(FLAT_SPREADSHEET)
    document = pyodr.open(str(path)).as_document_file().document()

    document.edit(
        '{"version":3,"ops":[{"op":"setCell","sheet":0,"column":0,"row":0,'
        '"from":{"type":"empty"},'
        '"value":{"type":"number","number":5,"text":"5"}}]}'
    )
    result = document.as_spreadsheet().recalculate()

    assert result.changed() == [pyodr.SheetPosition(0, 1, 0)]
    assert result.circular() == [pyodr.SheetPosition(0, 2, 0)]
    assert result.unevaluated() == []
    assert result.changed()[0].column == 1
    assert repr(result.changed()[0]) == "SheetPosition(0!B1)"
    assert document.recalculate().changed() == []


def test_recalculate_answers_every_document_type():
    document = pyodr.create_document(pyodr.FileType.opendocument_text)
    assert document.recalculate().changed() == []


PERCENT_SPREADSHEET = (
    '<?xml version="1.0" encoding="UTF-8"?>'
    '<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
    ' xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"'
    ' xmlns:number="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0"'
    ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"'
    ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
    ' office:version="1.3"'
    ' office:mimetype="application/vnd.oasis.opendocument.spreadsheet">'
    "<office:automatic-styles>"
    '<number:percentage-style style:name="N1">'
    '<number:number number:decimal-places="1" number:min-integer-digits="1"/>'
    "<number:text>%</number:text></number:percentage-style>"
    '<style:style style:name="ce1" style:family="table-cell"'
    ' style:data-style-name="N1"/>'
    "</office:automatic-styles>"
    '<office:body><office:spreadsheet><table:table table:name="s">'
    "<table:table-row>"
    '<table:table-cell table:style-name="ce1" office:value-type="percentage"'
    ' office:value="0.25"><text:p>25.0%</text:p></table:table-cell>'
    '<table:table-cell office:value-type="float" office:value="1">'
    "<text:p>1</text:p></table:table-cell>"
    "</table:table-row></table:table>"
    "</office:spreadsheet></office:body></office:document>"
)


def test_a_sheet_cell_states_its_number_format(tmp_path):
    path = tmp_path / "percent.fods"
    path.write_text(PERCENT_SPREADSHEET)
    document = pyodr.open(str(path)).as_document_file().document()
    sheet = document.root_element().first_child().as_sheet()

    assert sheet.cell(0, 0).number_format() == "0.0%"
    assert sheet.cell(1, 0).number_format() is None


def test_frame_line_exposes_its_endpoints():
    source = b"""<office:document
        xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
        xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
        xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
        office:mimetype="application/vnd.oasis.opendocument.graphics">
      <office:body><office:drawing><draw:page>
        <draw:line svg:x1="1cm" svg:y1="2cm" svg:x2="3cm" svg:y2="4cm"/>
        <draw:rect svg:width="1cm" svg:height="1cm"/>
      </draw:page></office:drawing></office:body>
    </office:document>"""
    document = pyodr.open(pyodr.File.from_memory(source)).as_document_file().document()
    frames = list(document.root_element().first_child())
    line = frames[0].as_frame().line()
    assert [str(line.x1), str(line.y1), str(line.x2), str(line.y2)] == [
        "1cm",
        "2cm",
        "3cm",
        "4cm",
    ]
    assert frames[1].as_frame().line() is None


FILLED_DRAWING = b"""<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
    office:version="1.3"
    office:mimetype="application/vnd.oasis.opendocument.graphics">
  <office:styles>
    <draw:gradient draw:name="G" draw:style="radial"
        draw:start-color="#ff0000" draw:end-color="#0000ff"
        draw:angle="45deg" draw:border="20%" draw:cx="25%" draw:cy="75%"/>
    <draw:hatch draw:name="H" draw:style="triple" draw:color="#3465a4"
        draw:distance="0.2cm" draw:rotation="450"/>
    <style:style style:name="g" style:family="graphic">
      <style:graphic-properties draw:fill="gradient"
          draw:fill-gradient-name="G"/>
    </style:style>
    <style:style style:name="h" style:family="graphic">
      <style:graphic-properties draw:fill="hatch" draw:fill-hatch-name="H"/>
    </style:style>
  </office:styles>
  <office:body><office:drawing><draw:page>
    <draw:rect draw:style-name="g" svg:width="4cm" svg:height="2cm"/>
    <draw:rect draw:style-name="h" svg:width="4cm" svg:height="2cm"/>
  </draw:page></office:drawing></office:body>
</office:document>"""


def test_frame_style_carries_gradient_and_hatch_fills():
    document = (
        pyodr.open(pyodr.File.from_memory(FILLED_DRAWING)).as_document_file().document()
    )
    frames = list(document.root_element().first_child())

    gradient_style = frames[0].as_frame().style()
    assert gradient_style.fill_hatch is None
    gradient = gradient_style.fill_gradient
    assert gradient.style == pyodr.GradientStyle.radial
    assert gradient.start_color.rgb() == 0xFF0000
    assert gradient.end_color.rgb() == 0x0000FF
    assert gradient.angle == pytest.approx(45)
    assert gradient.border == pytest.approx(0.2)
    assert gradient.center_x == pytest.approx(0.25)
    assert gradient.center_y == pytest.approx(0.75)

    hatch_style = frames[1].as_frame().style()
    assert hatch_style.fill_gradient is None
    hatch = hatch_style.fill_hatch
    assert hatch.style == pyodr.HatchStyle.triple
    assert hatch.color.rgb() == 0x3465A4
    assert str(hatch.distance) == "0.2cm"
    assert hatch.rotation == pytest.approx(45)


BITMAP_PAGE_DRAWING = b"""<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    office:version="1.3"
    office:mimetype="application/vnd.oasis.opendocument.graphics">
  <office:styles>
    <draw:fill-image draw:name="Red"><office:binary-data>iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC</office:binary-data></draw:fill-image>
  </office:styles>
  <office:automatic-styles>
    <style:style style:name="Mdp" style:family="drawing-page">
      <style:drawing-page-properties draw:fill="bitmap"
          draw:fill-image-name="Red" style:repeat="no-repeat"/>
    </style:style>
  </office:automatic-styles>
  <office:master-styles>
    <style:master-page style:name="M" draw:style-name="Mdp"/>
  </office:master-styles>
  <office:body><office:drawing>
    <draw:page draw:master-page-name="M"/>
  </office:drawing></office:body>
</office:document>"""


def test_page_background_carries_its_master_page_bitmap():
    document = (
        pyodr.open(pyodr.File.from_memory(BITMAP_PAGE_DRAWING))
        .as_document_file()
        .document()
    )
    background = document.root_element().first_child().as_page().background()

    assert background.fill_gradient is None
    assert background.fill_bitmap.repeat == pyodr.BitmapRepeat.no_repeat
    assert background.fill_bitmap.file.size() == 69
    assert background.fill_bitmap.href == ""


FONTWORK_DRAWING = b"""<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
    office:version="1.3"
    office:mimetype="application/vnd.oasis.opendocument.graphics">
  <office:body><office:drawing><draw:page>
    <draw:custom-shape svg:width="8cm" svg:height="2cm"><text:p>Fontwork</text:p><draw:enhanced-geometry svg:viewBox="0 0 21600 21600" draw:enhanced-path="M 0 0 L 21600 0 N M 0 21600 L 21600 21600 N" draw:text-path="true" draw:text-path-mode="shape"/></draw:custom-shape>
    <draw:custom-shape svg:width="8cm" svg:height="2cm"><draw:enhanced-geometry svg:viewBox="0 0 21600 21600" draw:enhanced-path="M 0 0 L 21600 0 L 21600 21600 Z N"/></draw:custom-shape>
  </draw:page></office:drawing></office:body>
</office:document>"""


def test_frame_text_path_is_set_for_fontwork_only():
    document = (
        pyodr.open(pyodr.File.from_memory(FONTWORK_DRAWING))
        .as_document_file()
        .document()
    )
    frames = list(document.root_element().first_child())

    assert frames[0].as_frame().text_path() == pyodr.TextPathMode.shape
    assert frames[1].as_frame().text_path() is None


SHADOWED_DRAWING = b"""<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
    xmlns:loext="urn:org:documentfoundation:names:experimental:office:xmlns:loext:1.0"
    office:version="1.3"
    office:mimetype="application/vnd.oasis.opendocument.graphics">
  <office:styles>
    <style:style style:name="s" style:family="graphic">
      <style:graphic-properties draw:shadow="visible"
          draw:shadow-offset-x="0.3cm" draw:shadow-offset-y="-0.1cm"
          draw:shadow-color="#f49100" draw:shadow-opacity="40%"
          loext:shadow-blur="0.05cm"/>
    </style:style>
    <style:style style:name="n" style:family="graphic">
      <style:graphic-properties draw:fill="none"/>
    </style:style>
  </office:styles>
  <office:body><office:drawing><draw:page>
    <draw:rect draw:style-name="s" svg:width="4cm" svg:height="2cm"/>
    <draw:rect draw:style-name="n" svg:width="4cm" svg:height="2cm"/>
  </draw:page></office:drawing></office:body>
</office:document>"""


def test_frame_style_carries_its_shadow():
    document = (
        pyodr.open(pyodr.File.from_memory(SHADOWED_DRAWING))
        .as_document_file()
        .document()
    )
    frames = list(document.root_element().first_child())

    shadow = frames[0].as_frame().style().shadow
    assert str(shadow.offset_x) == "0.3cm"
    assert str(shadow.offset_y) == "-0.1cm"
    assert shadow.color.rgb() == 0xF49100
    assert shadow.color.alpha == 102
    assert str(shadow.blur) == "0.05cm"

    assert frames[1].as_frame().style().shadow is None


DESCRIBED_IMAGES = b"""<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
    xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
    xmlns:xlink="http://www.w3.org/1999/xlink"
    office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.text">
  <office:body><office:text><text:p>
    <draw:frame><draw:image xlink:href="a.png"/><svg:title>A cat</svg:title></draw:frame>
    <draw:frame><draw:image xlink:href="b.png"/></draw:frame>
  </text:p></office:text></office:body>
</office:document>"""


def test_image_description_is_its_text_alternative():
    document = (
        pyodr.open(pyodr.File.from_memory(DESCRIBED_IMAGES))
        .as_document_file()
        .document()
    )
    frames = list(document.root_element().first_child())

    assert frames[0].first_child().as_image().description() == "A cat"
    assert frames[1].first_child().as_image().description() is None


COMMENTED_FODT = (
    '<?xml version="1.0" encoding="UTF-8"?>'
    "<office:document"
    ' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
    ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
    ' xmlns:dc="http://purl.org/dc/elements/1.1/"'
    ' office:mimetype="application/vnd.oasis.opendocument.text">'
    "<office:body><office:text><text:p>a<office:annotation>"
    "<dc:creator>Ann</dc:creator><text:p>note</text:p>"
    "</office:annotation>b</text:p></office:text></office:body>"
    "</office:document>"
)


def test_a_comment_reads_as_an_annotation(tmp_path):
    path = tmp_path / "comment.fodt"
    path.write_text(COMMENTED_FODT)
    document = pyodr.open(str(path)).as_document_file().document()
    paragraph = document.root_element().first_child()
    annotation = next(
        child
        for child in paragraph.children()
        if child.type() == pyodr.ElementType.annotation
    ).as_annotation()
    assert annotation.author() == "Ann"
    assert annotation.date() is None

    added = document.append_annotation(
        paragraph.as_paragraph(), "Bo", "2024-05-01T09:30:00Z", "more"
    )
    assert added.author() == "Bo"
    with pytest.raises(ValueError):
        document.append_annotation(paragraph.as_paragraph(), "", "", "a\nb")


def test_edit_fitting_answers_what_it_left_out():
    document = pyodr.create_document(pyodr.FileType.opendocument_spreadsheet)

    def write(column, kind):
        return {
            "op": "setCell",
            "sheet": 0,
            "column": column,
            "row": 0,
            "from": {"type": "empty"},
            "value": {"type": kind, "text": "written"},
        }

    ops = [
        write(0, "picture"),
        write(1, "string"),
    ]
    refused = document.edit_fitting(json.dumps({"version": 3, "ops": ops}))

    assert [(edit.index(), edit.op()) for edit in refused] == [(0, "setCell")]
    assert refused[0].message()
    sheet = document.root_element().first_child().as_sheet()
    assert walk_text(sheet.cell(1, 0)) == ["written"]
