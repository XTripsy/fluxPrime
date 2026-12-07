# fluxPrime

![Engine](https://img.shields.io/badge/Unreal%20Engine-5.6-blue)
![Version](https://img.shields.io/badge/Version-0.3.1--experimental-orange)
![Type](https://img.shields.io/badge/Plugin-Code--Only%20C%2B%2B-lightgrey)

`fluxPrime` is a Data-Oriented C++ crowd simulation plugin for Unreal Engine 5.6. Instead of spawning an `AActor` per agent, entities live as contiguous rows inside per-archetype, gameplay-tag-addressed Structure-of-Arrays (SoA) buffers, execute composable fragment pipelines, and render via Vertex Animation Textures (VAT) and Instanced Static Meshes (ISMC).

---

## Key Features

* **Tag-Addressed SoA Storage (`FFluxPrimeArchetypeDataStore`):** Separates entity attributes into contiguous typed raw buffers keyed by `FGameplayTag`, keeping active entities packed in `[0, ActiveEntityCount)` for cache-friendly iteration and fast swap-back compaction.
* **Zero-Actor Agent Overhead:** Simulates thousands of pooled agents without `AActor` or `UCharacterMovementComponent` ticks, driving visuals through batched `UInstancedStaticMeshComponent` transforms and VAT frame playback.
* **Composable Fragment Architecture:** Authors modules, simulation systems, state machines, transitions, abilities, and animation notifies as polymorphic `FInstancedStruct` fragments inside `UPrimaryDataAsset` configurations.
* **Authority-Aware Multiplayer Pipeline:** Separates server and client execution pipelines—servers run authoritative gameplay, navigation, combat, and the core Non-Virtual Interface (NVI) `FFluxPrimeSnapshotSystem` (`FFluxPrimeCrowdsSnapshotSystem`), while clients receive sequence-gated snapshots and run client-only `FFluxPrimeVisualInterpolationSystem`.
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
2. Ensure the following built-in Unreal Engine plugins are enabled in your `.uproject`:
   * `AnimToTexture`
   * `Niagara`
   * `StructUtils`
   * `GameplayTags`
   * `NavigationSystem`
   * `CoreOnline`
   * `DataValidation` *(Editor builds)*
3. Add the runtime modules to your game module's `.Build.cs`:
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
   * `UFluxPrimeDataStoreConfiguration`: Bind `FGameplayTag` keys to `UScriptStruct` buffer types and mark which buffers replicate to clients.
   * `UFluxPrimeStateConfiguration`: Define state nodes (`Idle`, `Walk`, `Ability`, `Dead`) and ordered transitions.
   * `UFluxPrimeCrowdsIdentity`: Link your mesh, `UFluxPrimeAnimationData`, state asset, pool size, and combat/movement stats.
   * `UFluxPrimeEntityCatalogConfiguration`: Register your archetype identities and pool capacities.
   * `UFluxPrimeSystemsConfiguration`: Add simulation `SystemFragments` in execution order and set mesh forward-axis orientation.
   * `UFluxPrimeModuleConfiguration`: Add `ModuleFragments` (Data, Systems, Spawner) referencing the assets above.
3. **Place in Level:** Subclass or place `AFluxPrimeCrowdsController` in your level, assign your `ModuleConfiguration`, `SystemsConfiguration`, and `EntityCatalogConfiguration`, and trigger spawning via `UFluxPrimeCrowdsWorldSubsystem`.

---

## Runtime Pipeline & Configuration

### Execution Flow
1. **Initialization:** `UFluxPrimeCrowdsWorldSubsystem` forwards typed `FInstancedStruct` requests to `UFluxPrimeCrowdsManager`, which validates catalog entries, creates one ISMC per archetype, and initializes authored `ModuleFragments`.
2. **Buffer Allocation:** The data module allocates typed tag buffers per archetype; the systems module copies system fragments and binds authority-appropriate executors.
3. **Ordered Tick:** Systems execute sequentially over active rows `[0, ActiveEntityCount)`:
   * **Generic Systems (`fluxPrime`):** Recast/Detour navigation, kinematic movement, boids separation, spatial grid queries, ground height alignment, health, VAT playback, client-only replicated visual interpolation (`FFluxPrimeVisualInterpolationSystem`), NVI snapshot framing (`FFluxPrimeSnapshotSystem`), and ISMC rendering.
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
#include "Framework/Debug/FluxPrimeBaseDebugSystem.h"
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

* Use `FLUXPRIME_REGISTER_STATE(Domain, StructType)` / `FLUXPRIME_REGISTER_STATE_INIT(...)` and `FLUXPRIME_REGISTER_TRANSITION(Domain, StructType)` / `FLUXPRIME_REGISTER_TRANSITION_INIT(...)` (or their `*_OWNED` variants) when adding custom state machine fragments.

---

## Debugging & Console Commands

Assign a `UFluxPrimeDebugConfiguration` Data Asset to your controller's `EntityDebug` component (`UFluxPrimeDebugComponent`, or `UFluxPrimeCrowdsDebugComponent`). Debug observers are read-only and stripped in Shipping builds (`#if !UE_BUILD_SHIPPING`).

| Console Command | Description |
| --- | --- |
| `Flux.Debug.Crowds <0\|1>` | Toggle crowd debug overlay rendering on or off |
| `Flux.Debug.List` | Print registered runtime debug system indices and their active status |
| `Flux.Debug.Set <Index> <0\|1>` | Enable or disable a specific debug observer entry at runtime |

---

## Current Scope & Constraints

* **Experimental Status (`0.3.1`):** APIs, fragment layouts, and editor workflows are under active iteration.
* **Index & Pool Limits:** Archetype indexing uses `int8` (maximum **128 archetypes** per catalog), and entity pool capacities/core stats use `int16` (maximum **32,767 entities** per archetype pool).
* **Execution Model:** Systems execute deterministically in authored order on the game thread rather than using a multithreaded job graph.
* **No Bundled Content:** The plugin ships without sample meshes, textures, or maps.

---
