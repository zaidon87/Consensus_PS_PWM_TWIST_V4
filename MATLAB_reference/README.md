# MATLAB / Simulink reference

## Files

- `MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx`: original model, unchanged.
- `param_phase_circuit4_20260216.m`, `twist_parameters.m`, `feeder_current.mat`: original model inputs.
- `extracted/hb_sm_local_ctrl_neighbor.m`: original local controller extracted from the model; ten identical copies were identified.
- `generate_vectors.m`: generates the MATLAB vectors for the host comparison.
- `on_target_vectors.m`: generates the twelve on-target reference cases.
- `run_original_model.m`: initialization and simulation entry point.

Use MATLAB R2024a with Simulink and the block libraries required by the original model. From the repository root:

```matlab
run('MATLAB_reference/generate_vectors.m')
run('MATLAB_reference/on_target_vectors.m')
```

To run the original switched model separately:

```matlab
run('MATLAB_reference/run_original_model.m')
```

The included vectors are sufficient for the host tests; regeneration is optional. The switched model was not executed during repository packaging. The original model control period is 100 us; the embedded implementation uses 400 us. See [simulation versus embedded](../documentation/SIMULATION_VS_EMBEDDED.md) for all differences.
