from pathlib import Path
p=Path('SerenityFlowUE59/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraStructureOperations.cpp')
s=p.read_text()
s=s.replace('''\t\t\tif (OldPin)\n\t\t\t{\n\t\t\t\tOldPin->BreakAllPinLinks();\n\t\t\t\tHlslNode->RemovePin(OldPin);\n\t\t\t}''','''\t\t\tif (OldPin && OldPin->GetOwningNodeUnchecked() == HlslNode)\n\t\t\t{\n\t\t\t\tOldPin->BreakAllPinLinks();\n\t\t\t\tHlslNode->RemovePin(OldPin);\n\t\t\t}''')
s=s.replace('const bool bRolledBack = UndoLastEdit(*System);','const bool bRolledBack = false;')
p.write_text(s)
