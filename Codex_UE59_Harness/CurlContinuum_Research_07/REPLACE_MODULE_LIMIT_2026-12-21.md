# replace schema receipt
The native source confirms replace requires `new_module_script_path`, but replacing the copied external function-call node fails with `STACK_GRAPH_INVALID` because the imported call node has no single parameter-map output link. This is the same structural limitation seen when removing old Update. The failure rolled back and no asset was saved.
