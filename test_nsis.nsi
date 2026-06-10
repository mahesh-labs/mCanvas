!include "MUI2.nsh"
Name "Test"
OutFile "test.exe"

!define MUI_CUSTOMFUNCTION_GUIINIT myGUIInit

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Function myGUIInit
  SetCtlColors $HWNDPARENT 0xE0E0E0 0x19191E
FunctionEnd

Section
SectionEnd
