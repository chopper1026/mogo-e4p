"""宿主夹具编译实际生成的三语词典。/ Compile the generated firmware catalog in host fixtures."""

from pathlib import Path
from pack_ui_locale import read_rows, render

UI = Path(__file__).resolve().parents[1] / "main/ui"


def locale_source():
    packed = render(read_rows(UI / "locale_catalog.inc"))
    return (UI / "ui_locale.c").read_text().replace('#include "locale_packed.inc"', packed)
