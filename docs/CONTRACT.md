# Interface contract

The contract between Session A and Session B is defined in `docs/PLAN.md` §5 (project model, EngineFacade, ProcessorRegistry, MCP tool registry). The code in `src/model/`, `src/engine/EngineFacade.h`, `src/engine/ProcessorRegistry.h` and `src/mcp/ToolRegistry.h` is authoritative once it exists. Change it only through PRs labelled `contract`.

## Changelog
- M0 (Session A): initial contract code: `src/model/{Ids.h,Model.h,Migrations.h}`, `src/engine/{EngineFacade.h,ProcessorRegistry.h,BuiltinProcessor.h}`, `src/mcp/ToolRegistry.h`. Additions beyond PLAN §5: `EngineOptions` + `createEngine(..., EngineOptions)`, `findBuiltin`, `createProcessorForType`, `encodeProcessorState`/`restoreProcessorState`, fader law `faderToGain` (0.8 = 0 dB), MCP schema helpers, `UiBridge` panel names.
- M1 (Session A): `ids::currentPattern` + `Project::getCurrentPattern/setCurrentPattern`, `Project::getStateCopy`; MCP: `Host`, `setHost/getHost`, `isPathAllowed`, AI log (`AiLogEntry`, `getAiLog`, `addAiLogEntry`, `getAiLogBroadcaster`, `isAiActive`); new target `syntra-instruments` with `registerInstrumentBuiltins()`.
- M2 (Session A): `ids::selectedChannel/recordQuantize/recordMode` + `Project::get/setSelectedChannel`, `get/setRecordQuantize`, `isRecordReplaceMode/setRecordReplaceMode`; MIDI convention for instruments (MPE-style member channels, pitch bend range 48) documented in `BuiltinProcessor.h`.
