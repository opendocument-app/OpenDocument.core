import json
from pathlib import Path

import pytest

import pyodr


def translate_offline(path, tmp_path):
    file = pyodr.open(str(path))
    output = tmp_path / "output"
    output.mkdir()
    service = pyodr.html.translate(file, pyodr.HtmlConfig())
    return service.bring_offline(str(output))


def render(path, config):
    service = pyodr.html.translate(pyodr.open(str(path)), config)
    content, _ = service.list_views()[0].write_html()
    return content


def test_html_config_defaults():
    config = pyodr.HtmlConfig()
    assert config.embed_images
    assert not config.embed_fonts
    assert not config.allow_external_content
    assert not config.pdf_enforce_permissions
    assert not config.editable
    assert config.editing_scope == pyodr.HtmlEditingScope.document
    assert config.editing_frame_prompt is None
    assert config.keyboard_navigation
    assert config.keyboard_shortcuts
    assert not config.collaborative_editing
    assert config.sheet_edit_on_click is None
    assert config.host_message_handler == ""
    assert config.host_origin == ""
    assert config.name_suffix == ""
    assert not config.fragment
    assert not config.pdf_annotation_mark_on_selection
    assert config.spreadsheet_gridlines == pyodr.HtmlTableGridlines.soft

    config.editable = True
    config.keyboard_navigation = False
    config.format_html = True
    config.spreadsheet_limit = pyodr.TableDimensions(100, 100)
    assert config.editable
    assert not config.keyboard_navigation
    assert config.spreadsheet_limit.rows == 100

    assert config.spreadsheet_cell_limit == 500000
    config.spreadsheet_cell_limit = None
    assert config.spreadsheet_cell_limit is None


def test_html_view_sheet_cut(csv_path):
    file = pyodr.open(str(csv_path))

    config = pyodr.HtmlConfig()
    service = pyodr.html.translate(file, config)
    assert all(view.sheet_cut() is None for view in service.list_views())
    assert [view.kind() for view in service.list_views()] == [
        pyodr.HtmlViewKind.document,
        pyodr.HtmlViewKind.sheet,
    ]
    assert all(view.page_size() is None for view in service.list_views())

    config.spreadsheet_limit = pyodr.TableDimensions(2, 1)
    config.spreadsheet_cell_limit = None
    service = pyodr.html.translate(file, config)

    cut = service.list_views()[1].sheet_cut()
    assert cut is not None
    assert (cut.content.rows, cut.content.columns) == (3, 2)
    assert (cut.rendered.rows, cut.rendered.columns) == (2, 1)


def test_html_config_color_scheme_defaults():
    config = pyodr.HtmlConfig()
    assert config.color_scheme == pyodr.HtmlColorScheme.light

    config.color_scheme = pyodr.HtmlColorScheme.system
    assert config.color_scheme == pyodr.HtmlColorScheme.system


def test_html_config_viewport_defaults():
    config = pyodr.HtmlConfig()
    assert config.viewport_mode == pyodr.HtmlViewportMode.automatic
    assert config.spreadsheet_viewport_mode is None
    assert config.viewport_content is None
    assert config.viewport_width is None
    assert config.initial_zoom is None
    assert config.lazy_layout is True
    assert config.lazy_loading is False

    config.viewport_mode = pyodr.HtmlViewportMode.fit_width
    config.spreadsheet_viewport_mode = pyodr.HtmlViewportMode.actual_size
    config.viewport_content = "width=420"
    config.viewport_width = 420
    config.initial_zoom = 1.5
    config.lazy_layout = False
    config.lazy_loading = True
    assert config.viewport_mode == pyodr.HtmlViewportMode.fit_width
    assert config.spreadsheet_viewport_mode == pyodr.HtmlViewportMode.actual_size
    assert config.viewport_content == "width=420"
    assert config.viewport_width == 420
    assert config.initial_zoom == 1.5
    assert config.lazy_layout is False
    assert config.lazy_loading is True


def test_viewport_mode_reaches_the_html(odt_path):
    # The C++ suite covers the mode matrix; this only proves the config crosses
    # the binding. A text document without margins is reflowing content, so
    # `automatic` resolves to `actual_size`.
    assert (
        '<meta name="viewport" '
        'content="width=device-width,initial-scale=1.0,user-scalable=yes"/>'
        in render(odt_path, pyodr.HtmlConfig())
    )

    fit_width = pyodr.HtmlConfig()
    fit_width.viewport_mode = pyodr.HtmlViewportMode.fit_width
    assert (
        '<meta name="viewport" content="width=device-width,user-scalable=yes"/>'
        in render(odt_path, fit_width)
    )

    # only paged content has a width to fit, hence the margins
    by_view = pyodr.HtmlConfig()
    by_view.viewport_mode = pyodr.HtmlViewportMode.fit_width_by_view
    by_view.text_document_margin = True
    assert "--odr-fit:view" in render(odt_path, by_view)

    raw = pyodr.HtmlConfig()
    raw.viewport_content = "width=420"
    assert '<meta name="viewport" content="width=420"/>' in render(odt_path, raw)


def test_page_layout_reaches_the_html(ods_path):
    # proves the layout crosses the binding; the C++ suite covers the rest
    config = pyodr.HtmlConfig()
    assert config.page_layout == pyodr.HtmlPageLayout.continuous
    assert 'data-odr-page-layout="single"' not in render(ods_path, config)

    config.page_layout = pyodr.HtmlPageLayout.single
    assert config.page_layout == pyodr.HtmlPageLayout.single
    assert 'data-odr-page-layout="single"' in render(ods_path, config)


def test_page_borders_reach_the_html(pdf_path):
    config = pyodr.HtmlConfig()
    assert config.page_borders
    assert ".odr-document.odr-document .odr-page{" not in render(pdf_path, config)

    config.page_borders = False
    assert ".odr-document.odr-document .odr-page{" in render(pdf_path, config)


def test_spreadsheet_grid_reaches_the_html(ods_path):
    # proves the switch crosses the binding; the C++ suite covers the rest
    config = pyodr.HtmlConfig()
    assert config.spreadsheet_grid is True
    assert 'data-odr-sheet-max="' in render(ods_path, config)

    config.spreadsheet_grid = False
    assert 'data-odr-sheet-max="' not in render(ods_path, config)


def test_editing_scope_reaches_the_html(odt_path):
    # proves the scope crosses the binding; the C++ suite covers the rest
    # the attribute, not the name: the script names it too
    assert 'data-odr-editing-scope="' not in render(odt_path, pyodr.HtmlConfig())

    config = pyodr.HtmlConfig()
    config.editable = True
    config.editing_scope = pyodr.HtmlEditingScope.paragraph
    assert 'data-odr-editing-scope="paragraph"' in render(odt_path, config)


def test_editing_frame_prompt_reaches_the_html(odt_path):
    config = pyodr.HtmlConfig()
    config.editable = True
    assert 'data-odr-frame-prompt="' not in render(odt_path, config)

    config.editing_frame_prompt = "Tippen"
    assert 'data-odr-frame-prompt="Tippen"' in render(odt_path, config)


def test_min_content_margin_reaches_the_html(odt_path):
    # The C++ suite covers where the floor lands; this only proves it crosses
    # the binding, unset sides and all.
    default = pyodr.HtmlConfig()
    assert default.min_content_margin.top is None
    assert ".odr-document{--odr-min-margin" not in render(odt_path, default)

    config = pyodr.HtmlConfig()
    config.min_content_margin.top = pyodr.Measure("12px")
    config.min_content_margin.left = pyodr.Measure("1cm")
    html = render(odt_path, config)
    assert ".odr-document{--odr-min-margin-top:12px;--odr-min-margin-left:1cm;}" in html
    assert "--odr-min-margin-right:" not in html


def test_translate_text(txt_path, tmp_path):
    html = translate_offline(txt_path, tmp_path)
    pages = html.pages()
    assert len(pages) == 1
    content = Path(pages[0].path).read_text()
    assert "hello text file" in content


def test_translate_csv(csv_path, tmp_path):
    html = translate_offline(csv_path, tmp_path)
    pages = html.pages()
    # a spreadsheet: a document view plus one per sheet
    assert len(pages) == 2
    content = Path(pages[-1].path).read_text()
    assert "alpha" in content
    assert "<table" in content


def test_translate_document(odt_path, tmp_path):
    html = translate_offline(odt_path, tmp_path)
    pages = html.pages()
    assert len(pages) == 1
    content = Path(pages[0].path).read_text()
    assert "Hello from pyodr!" in content


def test_html_service_views(odt_path):
    file = pyodr.open(str(odt_path))
    service = pyodr.html.translate(file, pyodr.HtmlConfig())

    views = service.list_views()
    assert len(views) == 1

    content, resources = views[0].write_html()
    assert "Hello from pyodr!" in content
    assert isinstance(resources, list)


def test_html_view_outlives_service(odt_path):
    file = pyodr.open(str(odt_path))

    # The service temporary is dropped immediately; the view must keep it
    # alive.
    view = pyodr.html.translate(file, pyodr.HtmlConfig()).list_views()[0]

    content, _ = view.write_html()
    assert "Hello from pyodr!" in content


def test_pagination_config_reaches_the_html(odt_path):
    config = pyodr.HtmlConfig()
    assert not config.text_document_pagination
    assert config.text_document_page_breaks
    assert config.text_document_page_borders
    assert config.text_document_page_animation
    assert config.text_scale == 1
    config.text_scale = 1.25
    config.text_document_pagination = True
    config.text_document_page_breaks = False
    config.text_document_page_borders = False
    config.text_document_page_animation = False
    html = render(odt_path, config)
    assert 'data-odr-pagination="true"' in html
    assert 'data-odr-page-breaks="false"' in html
    assert 'data-odr-page-borders="false"' in html
    assert 'data-odr-page-animation="false"' in html
    assert "--odr-text-scale:1.25" in html


def test_an_edit_session_applies_transactions(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    service = pyodr.html.translate(document, pyodr.HtmlConfig())
    assert service.is_editable()
    session = service.edit_session()
    run = document.root_element().first_child().first_child()

    result = json.loads(
        session.apply(
            json.dumps(
                {
                    "version": 3,
                    "base": 0,
                    "ops": [
                        {
                            "op": "insertText",
                            "id": run.identifier(),
                            "offset": 0,
                            "text": ">",
                        }
                    ],
                }
            )
        )
    )

    assert result["revision"] == 1
    assert service.edit_session().revision() == 1
    assert run.as_text().content().startswith(">")
    with pytest.raises(ValueError):
        session.apply('{"version":3,"base":5,"ops":[]}')


def test_what_renders_nothing_editable_has_no_session(pdf_path):
    service = pyodr.html.translate(pyodr.open(str(pdf_path)), pyodr.HtmlConfig())
    assert not service.is_editable()


def test_font_sources_reach_the_html(odt_path):
    config = pyodr.HtmlConfig()
    assert [source.type() for source in config.font_sources] == [
        pyodr.HtmlFontSource.Type.document,
        pyodr.HtmlFontSource.Type.system,
    ]
    url = "https://fonts.example/carlito.woff2"
    config.font_sources = [
        pyodr.HtmlFontSource.faces([pyodr.HtmlFontFace.url("Carlito", url)])
    ]
    assert config.font_sources[0].face_list()[0].location() == url
    assert f"src:url('{url}')" in render(odt_path, config)


def test_html_view_page_size():
    document = pyodr.create_document(pyodr.FileType.opendocument_presentation)
    view = pyodr.html.translate(document, pyodr.HtmlConfig()).list_views()[1]
    assert view.kind() == pyodr.HtmlViewKind.slide
    size = view.page_size()
    assert size.width > size.height > 0


def test_a_fragment_has_no_head(odt_path):
    config = pyodr.HtmlConfig()
    config.fragment = True
    html = render(odt_path, config)
    assert html.startswith('<div class="odr-fragment"')
    assert "<head" not in html
