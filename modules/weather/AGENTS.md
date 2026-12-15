# Weather module notes

Inherit [root AGENTS.md](../../AGENTS.md) and [shared module rules](../AGENTS.md). This directory is metadata only; product code belongs under addons/weather. Preserve existing Core backend/actor admission and administrator intent. No grants, executable entrypoints or implicit activation from metadata. Never expose the stored provider API key. Do not install or restart a live VDR without the required maintainer consent and preflight. Existing AGENTS.md rules remain unchanged.
