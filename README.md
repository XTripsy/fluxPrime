# fluxPrime

![Engine](https://img.shields.io/badge/Unreal%20Engine-5.6-blue)
![Version](https://img.shields.io/badge/Version-0.3.1--experimental-orange)
![Type](https://img.shields.io/badge/Plugin-Code--Only%20C%2B%2B-lightgrey)

`fluxPrime` is a Data-Oriented Entity Simulation Framework for Unreal Engine 5.6, with `fluxPrimeCrowds` as its production reference domain. Instead of spawning an `AActor` per entity, entities live as contiguous rows inside per-archetype, gameplay-tag-addressed Structure-of-Arrays (SoA) buffers, execute composable fragment pipelines, and render via Vertex Animation Textures (VAT) and Instanced Static Meshes (ISMC). The core module carries no crowd-specific types, so a second domain can reuse the same storage, system dispatch, snapshot pipeline, and editor validation contracts.

---

## Key Features

* **Tag-Addressed SoA Storage (`FFluxPrimeArchetypeDataStore`):** Separates entity attributes into contiguous typed raw buffers keyed by `FGameplayTag`, keeping active entities packed in `[0, ActiveEntityCount)` for cache-friendly iteration and fast swap-back compaction.
* **Zero-Actor Agent Overhead:** Simulates thousands of pooled agents without `AActor` or `UCharacterMovementComponent` ticks, driving visuals through batched `UInstancedStaticMeshComponent` transforms and VAT frame playback.
* **Composable Fragment Architecture:** Authors modules, simulation systems, state machines, transitions, abilities, and animation notifies as polymorphic `FInstancedStruct` fragments inside `UPrimaryDataAsset` configurations.
* **Domain-Neutral Core Contracts:** `Framework/Capabilities/` exposes neutral DTOs and virtual contracts (`FFluxPrimeConfigurationView`, `FFluxPrimeDataConsumer`, `FFluxPrimeSystemFacts`, `EFluxPrimeModuleRole`, `EFluxPrimeOrderClass`), and `FFluxPrimeDomainDescriptor` (in `Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h`) describes each domain, so the editor validates any domain without depending on a concrete runtime module.
* **Authority-Aware Multiplayer Pipeline:** Separates server and client execution pipelines—servers run authoritative gameplay, navigation, combat, and the template-method `FFluxPrimeSnapshotSystem` (`FFluxPrimeCrowdsSnapshotSystem`), while clients receive sequence-gated snapshots and run client-only `FFluxPrimeVisualInterpolationSystem`.
* **Integrated Editor Workbench (`fluxPrimeEditor`):** Provides an embedded Slate docking workbench (`SFluxPrimeDockSpace` under **Window → FluxPrime → FluxPrime Entity & Behavior Workbench**), visual state machine graph, scoped schema-tag binding, system auto-sorting, and cross-asset Data Validation decoupled from `fluxPrimeCrowds` via `Framework/Capabilities/`.

---

## Module Architecture

The plugin enforces strict unidirectional dependencies across three modules (`fluxPrimeCrowds -> fluxPrime <- fluxPrimeEditor`):

| Module | Type | Responsibility |
| --- | --- | --- |
| `fluxPrime` | Runtime | Core SoA storage, configuration base classes, capability contracts, system dispatch, networking transport, debug observer layer, and generic simulation/render systems |
| `fluxPrimeCrowds` | Runtime | Crowd world subsystem, manager, controller, spawning, targeting, state machine, abilities, animation notifies, pool compaction, batched snapshots, and Niagara projectile integration |
| `fluxPrimeEditor` | Editor | `fluxPrimeWorkbench`, asset authoring factories, scoped property customizations, Data Validation rules, and asset audit utilities |

* **Dependency Rule:** Modules extending core framework contracts only need `fluxPrime`. Gameplay modules interacting with crowd controllers, spawning, or crowd-specific systems must also link against `fluxPrimeCrowds`.

---

## Installation

1. Copy or clone the `fluxPrime` folder into your project's `Plugins/` directory (`<YourProject>/Plugins/fluxPrime`).
2. Ensure the following plugins are enabled in your project (they are already declared by `fluxPrime.uplugin`):
   * `AnimToTexture`
   * `Niagara`
   * `StructUtils`
   * `DataValidation` *(Editor only)*
3. Add the runtime modules to your game module's `.Build.cs`. `GameplayTags`, `NavigationSystem`, `Navmesh`, `AnimToTexture`, `StructUtils`, `Niagara` and `CoreOnline` come in transitively through `fluxPrime`, so only add the fluxPrime modules here:
   ```csharp
   PublicDependencyModuleNames.AddRange(new string[]
   {
       "fluxPrime",
       "fluxPrimeCrowds"
   });
   ```
4. Regenerate project files and build your Editor target.

---

## Quick Start

Because `fluxPrime` is code-only (`CanContainContent: false`), all configuration assets, VAT textures/materials, and controller Blueprints live in your project's `Content/` folder.

1. **Bake VAT Assets:** Prepare your `UStaticMesh` and bake animations using Unreal's `AnimToTexture` pipeline into a `UFluxPrimeAnimationData` asset (configuring clip frame ranges and notify entries).
2. **Author Core Configurations:** Right-click in the Content Browser under **fluxPrime** (or open **Window → FluxPrime → FluxPrime Entity & Behavior Workbench**) to create:
   * `UFluxPrimeDataStoreConfiguration`: Bind `FGameplayTag` keys to `UScriptStruct` buffer types and mark which buffers must also be allocated on local clients (`AvailableOnLocalClient`).
   * `UFluxPrimeStateConfiguration`: Define state nodes (`Idle`, `Walk`, `Ability`, `Dead`) and ordered transitions.
   * `UFluxPrimeCrowdsEntityConfiguration`: Link your mesh, `UFluxPrimeAnimationData`, state asset, pool size, and combat/movement stats.
   * `UFluxPrimeEntityCatalogConfiguration`: Register your archetype identities and pool capacities.
   * `UFluxPrimeSystemsConfiguration`: Add simulation `SystemFragments` in execution order and set mesh forward-axis orientation.
   * `UFluxPrimeModuleConfiguration`: Add `ModuleFragments` (Data, Systems, Spawner) referencing the assets above.
3. **Place in Level:** Subclass or place `AFluxPrimeCrowdsController` in your level. On its `CrowdsManager` component set `ManagerConfiguration` (your `UFluxPrimeModuleConfiguration`) and `EntityCatalogIdentity` (your `UFluxPrimeEntityCatalogConfiguration`); `SystemsConfiguration` is referenced by the Systems module fragment inside the module configuration, not by the actor. Then trigger spawning via `UFluxPrimeCrowdsWorldSubsystem`.

---

## Runtime Pipeline & Configuration

### Execution Flow
1. **Initialization:** `UFluxPrimeCrowdsWorldSubsystem` forwards typed `FInstancedStruct` requests to `UFluxPrimeCrowdsManager`, which validates catalog entries, creates one ISMC per archetype, and initializes authored `ModuleFragments`.
2. **Buffer Allocation:** The data module allocates typed tag buffers per archetype; the systems module copies system fragments and binds authority-appropriate executors.
3. **Ordered Tick:** Systems execute sequentially over active rows `[0, ActiveEntityCount)`:
   * **Generic Systems (`fluxPrime`):** Recast/Detour navigation, kinematic movement, boids separation, spatial grid queries, ground height alignment, health, VAT playback, client-only replicated visual interpolation (`FFluxPrimeVisualInterpolationSystem`), snapshot framing (`FFluxPrimeSnapshotSystem`, whose `ExecuteSystem` is implemented once on the base), and ISMC rendering.
   * **Crowd Systems (`fluxPrimeCrowds`):** Macro-registered state transitions, target acquisition, melee/projectile abilities, animation notifies, pool compaction, and batched crowd snapshots (`FFluxPrimeCrowdsSnapshotSystem`).

### Legacy Serialization Compatibility
* Historical class, struct, and property renames are maintained in `Config/DefaultfluxPrime.ini` under `[CoreRedirects]`.
* For backward compatibility with existing serialized assets, the manager properties `ManagerConfiguration` and `EntityCatalogIdentity` bind to `UFluxPrimeModuleConfiguration` and `UFluxPrimeEntityCatalogConfiguration`, respectively.

---

## Extending in C++

Custom simulation systems, states, transitions, and debug observers are implemented as `USTRUCT` fragments and registered with macros so both the runtime and `fluxPrimeWorkbench` discover them automatically:

```cpp
// MyCustomDebugSystem.h
#pragma once

#include "CoreMinimal.h"
#include "Framework/Systems/Debug/FluxPrimeBaseDebugSystem.h"
#include "MyCustomDebugSystem.generated.h"

USTRUCT(BlueprintType)
struct FMyCustomDebugSystem : public FFluxPrimeBaseDebugSystem
{
    GENERATED_BODY()

    void Initialized(const FFluxPrimeDebugInitContext& Context);
    void ExecuteDebug(const FFluxPrimeDebugExecuteContext& Context, FFluxPrimeDebugFrame& Frame) const;
};

// MyCustomDebugSystem.cpp
#include "MyCustomDebugSystem.h"
#include "Framework/Systems/Debug/FluxPrimeDebugSystemRegistry.h"

FLUXPRIME_REGISTER_DEBUG_SYSTEM(FMyCustomDebugSystem);
```

### Registering fragments

Use the registration macros so both the runtime executors and the Workbench pickers discover your structs:

* `FLUXPRIME_REGISTER_STATE(Domain, StructType)` / `FLUXPRIME_REGISTER_STATE_INIT(Domain, StructType, InitFn)`
* `FLUXPRIME_REGISTER_TRANSITION(Domain, StructType)` / `FLUXPRIME_REGISTER_TRANSITION_INIT(Domain, StructType, InitFn)`
* `FLUXPRIME_REGISTER_TRANSITION_WRAPPER*` variants for transition wrappers, including the `*_DEFAULT` form.
* Owner-scoped forms take the providing module first: `FLUXPRIME_REGISTER_STATE_OWNED(Owner, Domain, StructType)`, `FLUXPRIME_REGISTER_STATE_INIT_OWNED(Owner, Domain, StructType, InitFn)`, `FLUXPRIME_REGISTER_TRANSITION_OWNED(Owner, Domain, StructType)`, `FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(Owner, Domain, StructType, InitFn)`, and the matching `*_WRAPPER_OWNED` forms. The owner name lets `FFluxPrimeStateMachineRegistry::UnregisterOwner` remove exactly that module's entries.

### Authoring a second domain

The core does not know about `Crowds`; a domain is a set of fragments plus one `FFluxPrimeDomainDescriptor` registered at startup. The minimal checklist is:

1. Subclass `UFluxPrimeBaseEntityConfiguration` for the domain identity and return a unique domain name from `GetDomainName()`.
2. Implement domain modules as `FFluxPrimeBaseModule` fragments and report their `EFluxPrimeModuleRole` (`Data`, `Systems`, `Spawner`) so validation can check role cardinality and precedence.
3. Build the runtime systems from `FFluxPrimeBaseSystem` fragments, declaring `GetOrderClass()` (`PreSimulation`, `Navigation`, `Boids`, `Health`, `StateMachine`, `Prerequisite`, `Animation`, `Notify`, `Ability`, `Compact`, `Snapshot`, `Neutral`, `Interpolation`, `Render`) and server/client availability.
4. Where the domain replicates, subclass the template-method `FFluxPrimeSnapshotSystem` and override only the protected hooks (`OnSnapshotInitialized`, `OnSnapshotTick`, `OnSnapshotCompaction`, `GetRowStride`, `WantsRow`, `GetSendRowLimit`, `GetApplyRowLimit`, `WriteRow`, `FlushBatch`, `OnSnapshotApplied`, `ReadEnvelope`, `OnClientCompactionGenerationChanged`). Do not override `ExecuteSystem`.
5. Describe the domain with `FFluxPrimeDomainDescriptor` (identity class getter, `FFluxPrimeDomainLimits`, `RequiredModules`, `Precedence`, and optional `Validate` / `CanMoveTransition` callbacks) and register it with `FFluxPrimeStateMachineRegistry::Get().RegisterDomain(...)`. `fluxPrimeCrowds` does this in `FluxPrimeCrowdsStateRegistrations.cpp`.
6. Validate the result with the `FluxPrimeProfileCheck` commandlet (`-run=FluxPrimeProfileCheck -strict`) and the Workbench Data Validation, which check server and client system order, datastore consumers, and produced/consumed notify tags.

---

## Debugging & Console Commands

Assign a `UFluxPrimeDebugConfiguration` Data Asset to your controller's `EntityDebug` component (`UFluxPrimeDebugComponent`, or `UFluxPrimeCrowdsDebugComponent`). Debug observers are read-only and stripped in Shipping builds (`#if !UE_BUILD_SHIPPING`).

| Console Command | Description |
| --- | --- |
| `Flux.Debug.Crowds [0\|1]` | Sets the overlay's runtime enable flag; no argument enables it |
| `Flux.Debug.List` | Print registered runtime debug system indices and their active status |
| `Flux.Debug.Set <Index> <0\|1>` | Enable or disable a specific debug observer entry at runtime |

---

## Current Scope & Constraints

* **Experimental Status (`0.3.1`):** APIs, fragment layouts, and editor workflows are under active iteration.
* **Index & Pool Limits:** crowd type ids (`CrowdsTypes`) and runtime state ids are carried in `int8`, so a catalog addresses **128** crowd types and **128** global states (`FluxPrimeMaxGlobalStateCount`); pool capacities are capped at the **32,767** ISMC instance-id range, and the crowd domain rejects larger values rather than truncating. Other fields use the `FluxPrimeWrapper*` carrier structs (`int16` ids/sizes/health, `uint8` counts, `float` timing, `bool` flags, `int32` notify requests), with the expected struct type declared next to each tag binding.
* **Execution Model:** Systems execute deterministically in authored order on the game thread rather than using a multithreaded job graph.
* **Runtime Hardening:** Compaction advances a per-store generation that snapshot and interpolation systems use to snap swapped rows; notify handlers reject unresolved `NotifyID`; snapshot interpolation tags are optional on the server; the target system falls back to the least-loaded valid target past `MaxAttackersPerTarget`; kill events ignore already-dead rows; projectiles use the batched path only; and `NotifySpawnSFX` culls by distance and enforces a per-frame sound budget.
* **Scale Benchmark:** A standalone 3,000–5,000 entity @ 60 FPS capture is **pending**. Per-system trace evidence and the analysis tooling live under `Docs/perf/`; no end-to-end benchmark table is published until a recorded Unreal Insights trace and matching commit hashes back it.
* **No Bundled Content:** The plugin ships without sample meshes, textures, or maps.

---
