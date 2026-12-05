# fluxPrime

**Version:** `0.3.1` (Experimental)

**Engine:** Unreal Engine 5.6

fluxPrime is a C++ crowd simulation plugin using tag-addressed Structure-of-Arrays (SoA), pooled entities, Vertex Animation Textures (VAT), and instanced static meshes. Agents occupy rows in per-archetype buffers rather than owning an Actor each. Data assets compose module, system, state, ability, and notify fragments.

## Modules

| Module | Type | Responsibility |
| --- | --- | --- |
| `fluxPrime` | Runtime | Framework storage, configuration classes, dispatch, networking transport, capability contracts, debug infrastructure, and generic simulation/render systems |
| `fluxPrimeCrowds` | Runtime | Crowd controller and managers, spawning, targeting, state/ability/notify logic, snapshots, compaction, and Niagara projectile integration |
| `fluxPrimeEditor` | Editor | Authoring, Workbench, configuration resolution, validation, and asset audit tools |

Source lives in `Source/<module>/Public` and `Source/<module>/Private`. Consumers of crowd APIs must depend on `fluxPrimeCrowds`, not just `fluxPrime`. Core and editor tooling use framework contracts rather than a build dependency on the crowds module.

## Configuration

Runtime configuration classes live in `Source/fluxPrime/Public/Framework/Configurations/`:

- `UFluxPrimeModuleConfiguration`: ordered `ModuleFragments`.
- `UFluxPrimeSystemsConfiguration`: ordered `SystemFragments` and mesh orientation.
- `UFluxPrimeEntityCatalogConfiguration`: archetype entries and pool capacities.
- `UFluxPrimeDataStoreConfiguration`: gameplay tags, struct types, and client availability for buffers.
- `UFluxPrimeStateConfiguration`: state and transition authoring.
- `UFluxPrimeBaseEntityConfiguration`: shared entity fields and domain capabilities.
- `UFluxPrimeDebugConfiguration`: debug systems and budgets.

`UFluxPrimeCrowdsIdentity`, in `Source/fluxPrimeCrowds/Public/Data/FluxPrimeCrowdsIdentity.h`, extends the base entity configuration with animation and crowd gameplay properties. `UFluxPrimeAnimationData` lives in `Source/fluxPrime/Public/Generics/Data/FluxPrimeAnimationIdentity.h` and derives from the AnimToTexture data asset.

Some serialized properties retain older names: the manager's `ManagerConfiguration` points to `UFluxPrimeModuleConfiguration`, and `EntityCatalogIdentity` points to `UFluxPrimeEntityCatalogConfiguration`. Do not infer class names from those property names.

## Runtime

The world subsystem forwards typed `FInstancedStruct` requests to the crowd manager. The manager validates catalog identities, loads mesh/animation assets, creates one ISMC per archetype, and initializes authored modules. The data module allocates typed tag buffers; the systems module copies system fragments and registers authority-appropriate executors.

Systems execute in authored order over active rows. Generic systems provide navigation, movement, boids separation, spatial queries, ground alignment, health, VAT playback, interpolation, and rendering. Crowd systems provide state transitions, targeting, abilities, notify handling, recycling, and batched snapshots. Server/client flags select different pipelines; clients receive snapshots rather than duplicating authoritative gameplay.

The plugin includes editor validation and runtime data checks, but configuration order and compatible tag/struct mappings still matter. See [architecture](Docs/ARCHITECTURE.md) and [data flow](Docs/DATA_FLOW.md) for ownership and initialization details.

## Content ownership and migration

The plugin is code-only (`CanContainContent: false`). The former 32 plugin sample assets, including the example map and Manny/Quinn VAT samples, have been removed; they were not the production zombie implementation.

In the Carnifall host, production content is under `D:/UnrealProject/Carnifall/Content/Systems/fluxPrime` (`/Game/Systems/fluxPrime`):

- `ModuleConfiguration`, `SystemsConfiguration`, `DataStoreConfiguration`, `EntityCatalogConfiguration`, and `DebugConfiguration`
- `Crowd_Ranged`, `Crowd_Swarmer`, `CrowdState_Ranged`, and `CrowdState_Swarmer`
- `BP_FluxPrimeController`, `DC_Dead`, `DC_ProjectileRaged`, and `Test/`

These are host-owned assets, not bundled plugin content. Read the actual assets for configured tags, capacities, fragments, and dependencies; filenames alone do not establish those values.

Core redirects are maintained in the plugin's [Config/DefaultfluxPrime.ini](Config/DefaultfluxPrime.ini), including historical names and module-split redirects. Do not treat the host config directory as their canonical location.

## Development and documentation

Dependencies include AnimToTexture, Niagara, StructUtils, navigation modules, GameplayTags, and CoreOnline. DataValidation is enabled for editor targets. Module-specific dependencies are declared in each `Source/<module>/<module>.Build.cs`.

- [AGENTS.md](AGENTS.md): workspace ownership and UE 5.6 build/test commands.
- [Docs/ARCHITECTURE.md](Docs/ARCHITECTURE.md): current module and configuration map.
- [Docs/DATA_FLOW.md](Docs/DATA_FLOW.md): runtime sequencing and data ownership.
- [Docs/MODULAR_DEBUG_GUIDE.md](Docs/MODULAR_DEBUG_GUIDE.md): debug usage.
- `Docs/DECISIONS/`, `Docs/perf/`, and current asset acceptance checklists retain their supporting evidence.
- `Docs/archive/` contains historical reviews, superseded designs, and implementation plans with their original relative subpaths. They are not current architecture specifications.

`Docs/` is local and gitignored in this workspace. No performance target or gameplay acceptance result is implied by this overview.
