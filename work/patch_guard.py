from pathlib import Path
p=Path('SerenityFlowUE59/Plugins/VFXForge/Source/VFXForge/Private/VFXForgeNiagaraStructureOperations.cpp')
s=p.read_text()
old='''\t\t\t\t\t\tif (WritePin)\n\t\t\t\t\t\t{\n\t\t\t\t\t\t\tWritePin->BreakAllPinLinks();\n\t\t\t\t\t\t}'''
new='''\t\t\t\t\t\tif (WritePin)\n\t\t\t\t\t\t{\n\t\t\t\t\t\t\tfor (UEdGraphPin* Linked : WritePin->LinkedTo)\n\t\t\t\t\t\t\t{\n\t\t\t\t\t\t\t\tif (!Linked || !Linked->GetOwningNodeUnchecked()) continue;\n\t\t\t\t\t\t\t}\n\t\t\t\t\t\t\tWritePin->BreakAllPinLinks();\n\t\t\t\t\t\t}'''
assert old in s
p.write_text(s.replace(old,new,1))
