WeAct STM32G431 CoreBoard Long - KiCad symbol, footprints and 3D models (2 x 24 header pins)

Files
  WeAct.kicad_sym                                   symbol library, symbol WeAct_STM32G431_CoreBoard_Long
  WeAct.pretty/WeAct_STM32G431_CoreBoard_Long.kicad_mod        footprint, 3D model of the QFN48 board (STM32G431CBU6)
  WeAct.pretty/WeAct_STM32G431_CoreBoard_Long_QFP48.kicad_mod  same pads, 3D model of the QFP48 board (STM32G431CBT6)
  WeAct.3dshapes/*.step                             WeAct Studio STEP models (Long versions)
  WeAct_STM32G431_CoreBoard_Long_pinmap.csv         pad / signal / WeAct header pin map

Install in KiCad 7+
  Preferences > Manage Symbol Libraries: add WeAct.kicad_sym with nickname WeAct
  Preferences > Manage Footprint Libraries: add the WeAct.pretty folder with nickname WeAct
  Preferences > Configure Paths: add the environment variable WEACT_3DMODEL_DIR = full path to the WeAct.3dshapes folder
  (without this variable the footprint works, only the 3D model is not found)

Numbering
  Pads 1-24: row A (WeAct P4+P2), left to right, USB-C end on the left. Pad 1 = top-left, square.
  Pads 25-48: row B (WeAct P3+P1), left to right. Pad 25 = bottom-left, square.
  Pitch 2.54 mm, row spacing 15.24 mm, module 61.42 x 18.24 mm. USB-C and SWD are drawn on F.Fab only (approximate).

3D models
  Source: https://github.com/WeActStudio/WeActStudio.STM32G431CoreBoard (Hardware folder). The repository README does not state
  a license, so use these files for your own projects and check with WeAct Studio before redistributing them.
  The models are aligned so that the header pins coincide with the footprint pads (checked by exporting a board with both
  footprints to STEP). Z offset: the pin tips end flush with the bottom face of a 1.6 mm carrier board. Change the offset in
  Footprint Properties > 3D Models if you mount the module on sockets.
  Note: in WeAct's QFN48 model the pin header bodies are drawn on the component side (long pins up); in the QFP48 model the
  headers are on the bottom side (long pins down).
