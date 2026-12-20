# Niagara registered tool names

Generated from the FEntry registration array in
Source/VFXForge/Private/VFXForgeNiagaraToolset.cpp on 2026-10-06.
This lists entry names, not schema fields. Registration is not runtime, visual or
performance verification. Use live describe_toolset for arguments and
NiagaraBaselineHandoff.md for accepted coverage.

Isolated candidate supplement, 2026-10-09: `validate_niagara_stack` is separately registered by the native stack-audit helper. It checks declared SameScript dependencies for one exact stage script; read [scope and pending feedback tasks](NiagaraFeedbackTasks.md). This is not part of the historical 2026-10-06 production baseline or proof of complete variable/renderer dataflow.

Further isolated supplement: `audit_niagara_simulation` queues a CPU continuous timeline or GPU independently restarted private-preview audit; `poll_niagara_simulation_audit` retrieves the token. Optional explicit thresholds judge measured count/speed/center extent, not art. Read [sampling/metric limits](NiagaraSimulationAudit.md). Queue success is not capture success; neither profile proves persistent-particle cohorts or screen coverage.

Further isolated supplement: `validate_niagara_system_dependencies` inventories native ordered stages per enabled emitter and checks declared `AllScripts` dependencies. Read [dependency scope](NiagaraFeedbackTasks.md). Branch-aware variable dataflow, event handlers and renderer/fallback acceptance are not certified.

Further isolated supplement: `capture_niagara_input_guard` captures a read-only checkpoint consumed by guarded numeric literal edits. Read [preservation scope](NiagaraInputGuard.md); it is not a complete system, disk or art lock.

- `spawn_niagara_system`
- `set_niagara_parameter`
- `clear_niagara_parameter_override`
- `get_niagara_parameter`
- `activate_system`
- `list_user_parameters`
- `restart_system`
- `compile_niagara_system`
- `set_niagara_preview_simulation`
- `inspect_niagara_components`
- `author_magic_circle_system`
- `add_niagara_user_parameter`
- `remove_niagara_user_parameter`
- `set_niagara_user_parameter_default`
- `get_niagara_user_parameter_defaults`
- `add_niagara_texture_user_parameter`
- `get_niagara_texture_user_parameter`
- `set_niagara_texture_user_parameter`
- `configure_niagara_user_parameter_interface`
- `inspect_niagara_system`
- `inspect_niagara_script_graph`
- `export_niagara_recipe`
- `get_niagara_module_inputs`
- `set_niagara_module_input`
- `set_niagara_module_input_source`
- `set_niagara_module_input_random_range`
- `set_niagara_module_child_literal`
- `set_niagara_module_input_curve`
- `set_niagara_module_curve`
- `get_niagara_module_input_curve`
- `get_niagara_renderer_properties`
- `add_niagara_renderer`
- `remove_niagara_renderer`
- `move_niagara_renderer`
- `set_niagara_renderer_property`
- `get_niagara_ribbon_link_order_binding`
- `set_niagara_ribbon_link_order_binding`
- `create_niagara_system`
- `create_niagara_emitter`
- `add_niagara_emitter`
- `clone_niagara_emitter_instance`
- `copy_niagara_emitter_instance_between_systems`
- `remove_niagara_emitter`
- `add_niagara_module`
- `create_niagara_scratch_pad_module`
- `expose_niagara_scratch_pad_add_inputs`
- `layout_niagara_scratch_pad_graph`
- `build_niagara_scratch_pad_example`
- `remove_niagara_module`
- `replace_niagara_module`
- `move_niagara_module`
- `set_niagara_module_enabled`
- `add_niagara_event_handler`
- `remove_niagara_event_handler`
- `add_niagara_simulation_stage`
- `remove_niagara_simulation_stage`
- `move_niagara_simulation_stage`
- `set_niagara_emitter_simulation`
- `set_niagara_emitter_local_space`
- `set_niagara_emitter_randomness`
- `read_niagara_gpu_sim_cache`
- `begin_niagara_gpu_sim_cache`
- `poll_niagara_gpu_sim_cache`
