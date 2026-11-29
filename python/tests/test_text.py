import pytest

import pyodr


def test_text_of_a_document_file(odt_path):
    assert pyodr.text.translate(pyodr.open(str(odt_path))) == (
        "Hello from pyodr!\nSecond paragraph\nBulleted\n1. First\n2. Second\n"
    )


def test_text_of_a_document(odt_path):
    document = pyodr.open(str(odt_path)).as_document_file().document()
    assert pyodr.text.translate(document).startswith("Hello from pyodr!\n")


def test_text_of_a_sheet(csv_path):
    assert pyodr.text.translate(pyodr.open(str(csv_path))) == (
        "name\tvalue\nalpha\t1\nbeta\t2\n"
    )


def test_text_refuses_a_type_without_text(json_path):
    file = pyodr.open(str(json_path))
    assert not file.capabilities().translate_text
    with pytest.raises(Exception):
        pyodr.text.translate(file)
