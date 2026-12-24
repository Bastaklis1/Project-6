# Catalogue comparison
before: F:\Isolated\Project6-baseline\BASELINE-schema6-2026-11-30.tsv  (31014 shaders with schema-5/6 data)
after : F:\Isolated\Project6-baseline\kit-post-2026.11.25\shader-catalogue.tsv  (31014 shaders with schema-5/6 data)

sanity: shaders with identical raw hash but different flow hash: 0 (must be 0; non-zero means the walker rules changed between the files)

| stage | before | after | survive by hash | lost | new | lost with a flow match in NEW | 1:1 pairs | ambiguous groups (lost shaders) | lost, no flow match |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| cs | 24 | 24 | 24 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| ds | 2 | 2 | 2 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| gs | 5 | 5 | 5 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| hs | 2 | 2 | 2 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| ps | 29955 | 29955 | 29955 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| vs | 1026 | 1026 | 1026 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |
| ALL | 31014 | 31014 | 31014 (100.0%) | 0 | 0 | 0 | 0 | 0 | 0 |

## How to read this
- Of 31014 shaders before the patch, 31014 are byte-identical afterwards (same hash). That is the first-line answer: nothing needs a fingerprint for those.
- 0 are not. For 0 of them a NEW shader with the same flow hash exists: 0 as unique 1:1 candidates, 0 inside ambiguous groups. 0 have no flow match (changed code, removed, or not exercised in the after-session).
- A 1:1 candidate is evidence, not proof. Coverage matters: if the after-session did not visit the same content, absent shaders were probably just never created.
