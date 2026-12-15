Throwaway fixtures for A5 HydrologyModule AC 1 (not real manifests; hosting stages own the production entries).

Each directory holds a `.diaapp` plus a `host.diagame` that imports it; validate `host.diagame` (composition checks
only run on the composed manifest). Automated consumer: `Dia/DiaCLI/tests/test_validate_hydrology_manifest.py`.

- `valid/`: HydrologyModule listed after WorldStepModule and WeatherModule, every hard dependency present. Accepted.
- `negative_order/`: HydrologyModule listed before WorldStepModule. Rejected with REQUIRES_TICK_AFTER_ORDER.
- `negative_missing_dependency/`: WorldGenerationModule omitted. Rejected with REQUIRES_DEPENDENCY_MISSING naming
  HydrologyModule and WorldGenerationModule.
