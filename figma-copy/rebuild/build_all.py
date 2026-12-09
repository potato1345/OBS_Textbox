"""Baut alle 16 figma-copy-SVGs neu (Phase A): 7 Capture-Surfaces, 8 tb-*-Surfaces (../build_tb_ui.py), Grid."""
import runpy, sys
from pathlib import Path
here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
for m in ("textbox_dock", "ptz_dock", "advss_dock", "dk_dock", "advss_settings_allgemein", "advss_settings_makro",
          "localvocal_filterdialog"):
    runpy.run_path(str(here / f"{m}.py"), run_name="__main__")
runpy.run_path(str(here.parent / "build_tb_ui.py"), run_name="__main__")
runpy.run_path(str(here / "figma_normalize.py"), run_name="__main__")
runpy.run_path(str(here / "build_grid.py"), run_name="__main__")
runpy.run_path(str(here / "figma_normalize.py"), run_name="__main__")
