# Niagara validation

`compile_niagara_system` reports compilation only. A green compile does not establish a valid stack or renderer-info binding. Its response now explicitly states this scope and points to `VFXReview.get_niagara_compile_diagnostics`.

`get_niagara_compile_diagnostics` preserves legacy compile fields and also runs the existing owned-copy stack inspector. New fields: `stack_validation_performed`, `stack_validation_complete`, `stack_error_count`, `stack_warning_count`, `technical_validation_passed`, `validation_status`, and nested `stack_validation`.

Warnings/errors in either compilation or stack validation prevent `technical_validation_passed`. A failed or truncated stack read yields `validation_status=incomplete`, never a pass. Info notes alone do not block this technical check. Counts include native parent aggregate issues and detailed child feedback, not a count of unique root causes.

The stack inspector exports native `UNiagaraDataInterface::GetFeedback` descriptions in addition to aggregate FStackIssue messages. A missing sprite renderer now reports its actual native text with `data_interface_class`, `input_name`, emitter, stage and module. Fix delegates are never executed or exposed as callable handles; warnings are not dismissed.

Inspection uses isolated stack/script copies and retains the existing source revision/dirty-state preservation check. It does not promise coverage of every unexposed input or DI contract. It is not runtime correctness, GPU performance, capture-time accuracy, visual approval or production readiness.

Regression suite: `VFXForge.Niagara.Validation`. A staged copy can be explicitly tested using `-ForgeStackValidationAsset=/Game/.../Asset.Asset`; never point a test build at the artist's live project as its host.
