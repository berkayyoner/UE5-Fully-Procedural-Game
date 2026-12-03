# Half Sword: Reverse-Engineering Analysis (Physics, Combat, Injury)

Scope: static, read-only inspection of the local install. Nothing was modified, run, hooked or decrypted.
Date: 2026-11-11. Build: `++Halfsword+Main-CL-2980`, Unreal Engine 5, project `HalfswordUE5`.

## 0. Confidence legend and hard limit

| Tag | Meaning |
|---|---|
| **[CONFIRMED]** | Directly observed in a file, binary string, or pak header. |
| **[INFERRED]** | Reasoned from names and structure. Plausible, not proven. |
| **[UNKNOWN]** | Cannot be known without reading the encrypted game data. |

**Hard limit.** All game logic (Blueprints, data assets, physics assets, tuning numbers) lives in `pakchunk0-Windows.pak`, and its index is encrypted. Evidence:

- Footer of both paks: version 11, "encrypted index" flag byte = `1`.
- Index of the main pak starts at offset 9,941,706,227, size 1,903,120 bytes. The first bytes are high-entropy (`2f3f70250eee760f f1909f8d763f2d9e ...`), not the usual plaintext mount-point string.
- `pakchunk0optional-Windows.pak` is also encrypted (`db995fcc8f177da3 ...`).

Recovering the AES key from the executable would bypass the developer's protection, so I did not do it. As a result, **no mass, friction, damage threshold, stiffness gain or Blueprint graph is stated below as fact.** Section 8 lists exactly what remains unknown.

## 1. What is actually confirmed

### 1.1 Engine and physics backend [CONFIRMED]
`HalfSwordUE5-Win64-Shipping.exe` (154 MB) was scanned for ASCII and UTF-16 strings (337,694 strings).

- 372 `p.Chaos.*` console variables are present, e.g. `p.Chaos.Collision.CCD.*`, `p.Chaos.Collision.EnableManifoldGJKInject`, `p.Chaos.CCD.*`. The physics solver is therefore Epic's **Chaos**. PhysX is not used for simulation.
- Modules linked: `/Script/Chaos`, `ChaosCaching`, `ChaosCloth`, `ChaosClothAssetEngine`, `ChaosFleshEngine`, `ChaosSolverEngine`, `ChaosVehicles`.
- Build paths embed `C:\Halfsword\Engine\Source\...`: the developer builds a custom engine tree, but the executable contains almost no game-specific C++ symbols. **The game is essentially Blueprint-driven on top of stock engine modules.**
- `CCD` (continuous collision detection) settings exist in the engine, which matters for fast weapon swings (see 3.4). Whether the game enables CCD per body is [UNKNOWN].

### 1.2 Active-ragdoll toolkit shipped in the binary [CONFIRMED]
The exe and manifest include the **PhysicsControl** plugin (`Engine/Plugins/Experimental/PhysicsControl/PhysicsControl.uplugin`) and the **PhysicalAnimation** component. Strings found:

- Classes: `UPhysicsControlComponent`, `APhysicsControlActor`, `UPhysicsControlInitializerComponent`, `UPhysicsControlBPLibrary`, `UPhysicalAnimationComponent`.
- Data types: `PhysicsControlProfileAsset`, `PhysicsControlCharacterSetupData`, `PhysicsControlLimbSetupData`, `PhysicsControlLimbBones`, `PhysicsControlData`, `PhysicsControlModifierData`, `PhysicalAnimationProfile`, `PhysicalAnimationData`.
- Control types: `EPhysicsControlType::ParentSpace`, `EPhysicsControlType::WorldSpace`.
- Tunables exposed by the engine: `AngularStrength`, `AngularDampingRatio`, `AngularExtraDamping`, `AngularTargetVelocityMultiplier`, `LinearStrength`/`LinearDampingRatio` families, `StrengthMultiplier`, `DampingRatio`, `ExtraDamping`.
- Blueprint-callable functions present: `SetAllBodiesBelowSimulatePhysics`, `SetPhysicsBlendWeight`, `ApplyPhysicalAnimationProfileBelow`, `ApplyPhysicalAnimationSettingsBelow`; events `OnComponentHit`, `OnTakeAnyDamage`.

Caveat: these strings exist because the plugin is compiled into the binary. That proves it is **available**, not that the game's characters use it rather than classic physical animation or a custom constraint rig (see 2.2).

### 1.3 Asset inventory from `Manifest_UFSFiles_Win64.txt` [CONFIRMED]
40,189 files listed, 13,354 `.uasset` under `HalfswordUE5/Content`. Counts I re-derived:

| Group | `.uasset` count |
|---|---|
| Assets/Weapons | 2,337 (Swords 546, Shields 229, Maces 193, Tools 191, Polearms 160, Poleaxes 158, Reforged 155, Hafted 133, Messers 107, Casted 92, Axes 51, Daggers 49) |
| Assets/Armor | 1,575 (Head 382, Chest 211, Arm 116, Neck 95, Shoulder 93, Hand 81, Mail 70, Leg 59) |
| Character/Skeleton/Animation | 1,193 |
| Assets/Traps | 75 |

## 2. Physics system

### 2.1 Single physical character, many variants [CONFIRMED names, INFERRED structure]
`Character/Blueprints/`: base `Willie_BP`; subclasses `Willie_BP_Zombie`, `_Skeletron`, `_BlackKnight`, `_NoBrain`, `_DressUp`, unique `Willie_BP_FalconBoss`, `Willie_BP_GrimReaper`; `Willie_Torso_BP`; AI in `AI_BP`. Enemies are variants of one physical body, not separate rigs. `Willie_BP_NoBrain` suggests the AI/brain can be removed from the same body (a pure ragdoll).

### 2.2 Active ragdoll [INFERRED, strongly supported]
Evidence set:
1. PhysicsControl and PhysicalAnimation code are shipped (1.2).
2. Several physics assets exist: `Willie_PhysicsAsset_Capsules`, `_Capsules1`, `_Convex`, `Willie_BoneCore_PhysicsAsset1`.
3. Animations (1,193 assets) drive targets, e.g. `Anim_Hands_Grab`, `Anim_Hands_GrabFound_R`.
4. HUD has per-limb stamina sprites (3.3), which only makes sense if limbs are individually actuated.

Likely model: animation provides a target pose; per-joint spring-damper drives pull the physical body toward it; strength can be reduced per limb so the body goes limp. The textbook form is `tau = Kp*(theta_target - theta) + Kd*(omega_target - omega)`. This matches the engine's `AngularStrength`/`DampingRatio` parameters but **the game's actual gains are [UNKNOWN]**.

### 2.3 Collision shapes [CONFIRMED names]
- Capsule vs convex variants of the same physics asset suggest a quality/performance choice (cheap capsules vs accurate convex hulls). Which is used when is [UNKNOWN].
- Clothing and armor have separate physics assets: `Character/Skeleton/Physic_Asset/Cloth/Willie_PhysicsAsset_{Capsules,Convex,Mixed}_Cloth_{UpperBody,LowerBody}_{Thick,Thin}`. Cloth/armor layers add their own collision bodies. Thickness variants imply different collision volumes per garment weight.
- Split bodies: `Parts/Willie_PhysicsAsset_spine_02_NoHead`, `..._NoHead_Clothing`, `Willie_PhysicsAsset_spine_05`. These are replacement physics assets for a body after parts are removed (see 4).

### 2.4 Physical materials [CONFIRMED names, values UNKNOWN]
`Character/Material/`: `PM_Flesh`, `PM_Flesh_Grippy_Feet`, `PM_Fabric`, `PM_Leather`, `PM_Mail`, `PM_Metal`, `PM_Stone`, `PM_Wood`, `GrippyPhysMat`, and a joke-named `PM_Shit`. Engine defaults also ship: `PhysMat_Metal`, `PhysMat_Rubber`, `DefaultPhysicalMaterial`, `DefaultDestructiblePhysicalMaterial`.

Standard UE physical-material fields are friction, restitution and density. The per-material numbers are [UNKNOWN]. Reasonable reading: the material determines surface response and probably which sound/VFX plays. The armor enum `Armor_Material_Type_Enum` and weapon enums `Enum_Weapon_Material_Type`, `Steel_Type`, `SecondaryMetal_Type` suggest material also feeds damage/protection logic.

### 2.5 Weapon stuck / constraints [CONFIRMED names]
`Blueprints/Utility/Constraint_Weapon_Stuck_BP`, `Constraint_Zero`, `BP_Constraint_Bite`. A physics constraint is spawned to bind a weapon in a body (stuck blade) and to model biting/holding. Constraint breaking thresholds are [UNKNOWN] (the engine exposes `LinearBreakThreshold`/`AngularBreakThreshold`).

### 2.6 Grip and hands [CONFIRMED names]
`Enums: GripType_Enum, SwitchGrip_Type_Enum, Enum_ReverseGripType`; `Anim_Hands_Grab*`; `PM_Flesh_Grippy_Feet`; `GrippyPhysMat`. Grip is a first-class mechanic: grip type can be switched or reversed (half-swording, reverse grips). Mechanism (joint vs friction hold) is [UNKNOWN].

### 2.7 Destructibles and world physics [CONFIRMED names]
`BPI_Destructible`, `BP_Structure_Plank_Destructible_*`, `BP_Barrel_Destructable_Constraits`, `BP_TearDown_Barricade_*`, `BP_Physical_Clutter_Spawner`. Breakable props use constraint-joined pieces.

## 3. Combat mechanics

### 3.1 Weapon model [CONFIRMED names]
- Items: `BP_GameItem`, `BP_GameItem_Weapon`, `BP_GameWeapon`; parts struct `Str_WeaponParts`.
- Forge: `GameLogic/Forge/BP_GameWeapon_Customizable_*` for Sword (Arming/Short/Long/Great), Mace, Hafted, Polearm, Pollaxe, Casted, Messer, each with Short/Long variants; `Weapon_Forge_BP`; `Str_CurrentlyForgedWeapon`; `SG_Forged_Weapon_Test`.
- Enums: `Enum_WeaponType`, `Enum_WeaponType_Specific`, `Enum_Weapon_Customization_Type`, `Enum_Weapon_Material_Type`, `Steel_Type`, `SecondaryMetal_Type`.

Reading [INFERRED]: weapons are assembled from parts (blade, guard, grip, pommel, material) so geometry, mass distribution and material are player-configurable, which changes swing feel and damage.

### 3.2 Attack structure [CONFIRMED names]
`Enum_AttackType`, `Enum_Attack_Sequence`, `Enum_Attack_SwingStage`, `Enum_AttackTarget`, `MeleeCombatRange_Enum`, `AI_AttackStage_Enum`, `AI_CombatBehavior_Enum`, `AI_Strafe_Enum`, `Enum_AI_Behavior_State`.

Reading [INFERRED]: attacks are staged (wind-up, swing, recovery), have a chosen target region, and AI uses range bands plus strafing. Player attacks are most likely physics-driven by limb drives rather than canned damage animations. Stage durations and AI weights are [UNKNOWN].

### 3.3 Defense, parry, fencing [CONFIRMED names]
Interfaces: `BPI_CanParry`, `BPI_Fencing`, `BPI_WeaponInteraction`, `BPI_ComplexCollision`. Shields are a large asset class (229). A parry is a collision outcome gated by the "can parry" contract, not a dedicated button state (the interface name only says an object can parry; how is [UNKNOWN]).

### 3.4 Damage computation [UNKNOWN, with a plausible model]
No damage formulas are visible. The engine does expose `OnComponentHit` and `OnTakeAnyDamage`. A common design consistent with the assets: damage scales with the weapon tip's velocity and effective mass (`E = 1/2 m v^2`), contact region, and the armor layer's protection at that point. `Str_ArmorProtection` and `Str_ArmorElements` are structs that very likely hold per-piece protection data. Numbers are [UNKNOWN].

### 3.5 Stamina [CONFIRMED sprites]
`UI/UI_Sprites/UI_Stamina_Arm_L`, `UI_Stamina_Arm_R`, `UI_Stamina_LowerBody`. There are three stamina pools shown: left arm, right arm, lower body. Arm pools presumably govern swing/grip strength and the lower body governs movement/balance [INFERRED]. Drain and regen rates are [UNKNOWN].

### 3.6 Equipment and protection [CONFIRMED names]
Slots: `ArmorSlots_Enum`, `Enum_InventorySlot`; layers `Enum_MaterialLayer`, `Enum_Clothing_Material`, `Armor_Material_Type_Enum`; armor categories Head/Chest/Arm/Neck/Shoulder/Hand/Mail/Leg/Feet; `BP_ArmorActor`, `BP_GameArmor`. Armor is physical actors with collision attached to the body (see 2.3), with data structs for protection.

## 4. Injury and dismemberment system

### 4.1 Body model [CONFIRMED names]
- `Willie_Bones_Enum`, `BodyPart_Enum`, `HideBodyPart_Enum`, `Str_Character_Body_Condition`, `Str_CharacterCondition`.
- Severing: `BPI_Dismember`, `Enum_DismembermentPart`, `Severable_BodyParts_Enum`.
- Physics for the headless torso: `Willie_PhysicsAsset_spine_02_NoHead`.

Reading [INFERRED]: injury state is tracked per body part (`Str_Character_Body_Condition`), hits are resolved to a bone, and a severable subset of parts can be detached. `HideBodyPart_Enum` implies that on severing the original limb mesh is hidden and replaced by separate physics bodies/gibs. Which parts are severable, and what damage/impact is required, is [UNKNOWN].

### 4.2 Bleeding, wounds, bruising [CONFIRMED names, mechanism INFERRED]
- Blood: `RT_Blood` (a render target), `CRT_DamageMask` (custom render target), `BPC_RuntimeVertexPaintAndDetectionComponent`, `BPI_VertexPaint`, plugin `VertexPaintDetectionPlugin` (config shipped in manifest).
- Decals/VFX: `Effects/Blood/Decal/Wound_Decal_N`, `GHM/Wound_Decal_Mat`, `NewBloodSystem/{Blood_BP_P4, RunningBlood_BP, BP_BloodDecal, Blood_Weapon_Trailing}`, `SPLATS_MATS/bloodVPbleedingNoise`, `D_Blood_Dripping_Master`, `BloodyFootPrints/*`.
- Bruising: `Character/Material/Textures/FrankBruiseMap_01`. Burn: `BurnTextures-Frank/*`.
- Burning/fire: `Effects/FireSystem/*`, `FirePropergationTech`.

Reading [INFERRED]: damage is visualised at runtime by painting vertex colors / render-target masks on the body mesh, so wounds appear where hits landed and blood runs and drips along surfaces. Blood trails off weapons (`Blood_Weapon_Trailing`) and bloody footprints persist. The vertex-paint plugin can also report which material/layer was hit, so it may double as a hit-location detector (name says "Detection").

### 4.3 Player feedback [CONFIRMED sprites]
`UI_Blood_Head`, `UI_Blood_Arm_L/R`, `UI_Blood_Leg_L/R` (per-region wound indicators); `UI_Blood_Screen_1..3`, `UI_Vignette_Damage`, `UI_Vignette_Dark` (screen overlays); `UI_HUD_Hot`, `UI_HUD_Cold` (temperature); `UI/HUD/UI_Widget_HUD_HealthBar`. Injury is communicated per limb (head, both arms, both legs) rather than as a single health total, though a health bar widget also exists.

### 4.4 Other harm sources [CONFIRMED names]
Traps (`Assets/Traps`: spikes, pits, chains, levers, logs), `Effects/Wasps` and `Effects/Bugs`, `BP_Spit`, `VFX_Spilling_Posion`, `Enum_LiquidType`, fire. Environment hazards share the same damage plumbing via `DmgTypeBP_Environmental` (engine damage type asset present in manifest).

## 5. How the pieces likely fit [INFERRED]

1. Player input drives limb targets; PD-style drives move the ragdoll arms and body, limited by per-limb stamina.
2. The weapon is a physics body whose geometry/mass come from forged parts and material.
3. Chaos resolves collisions; `OnComponentHit` or complex-collision interfaces determine hit bone, material and relative speed.
4. Armor and clothing collision layers absorb or pass damage according to `Str_ArmorProtection`.
5. Resulting damage updates `Str_Character_Body_Condition`; effects follow: blood/wound painting, HUD sprites, reduced limb strength, constraint stuck/bite, and for severe hits `BPI_Dismember` swaps in the `NoHead`/part physics assets.
6. AI (`AI_BP`) uses stage and range enums, plus sound and light detection (`BP_SoundDetection_Sphere`, `BP_LightDetectionCollider_*`).

Steps 3 to 5 are the least certain; the structure is inferred from names only.

## 6. Evidence index

| Claim | Source | How to reproduce |
|---|---|---|
| Chaos solver, 372 CVars | `Binaries/Win64/HalfSwordUE5-Win64-Shipping.exe` strings | extract ASCII strings, grep `^p\.Chaos\.` |
| PhysicsControl/PhysicalAnimation present | same exe strings; `Manifest_UFSFiles_Win64.txt` line for `Engine/Plugins/Experimental/PhysicsControl/PhysicsControl.uplugin` | grep `PhysicsControl` |
| Build id | exe string `++Halfsword+Main-CL-2980` | grep |
| Pak encrypted | pak footer: version 11, flag byte 1; index at 9,941,706,227 | read last 221 bytes of `pakchunk0-Windows.pak` |
| Asset names (all of sections 2 to 4) | `Manifest_UFSFiles_Win64.txt` (40,189 lines) | grep the quoted names |
| Per-limb stamina and wound sprites | manifest: `UI/UI_Sprites/UI_Stamina_*`, `UI_Blood_*` | grep `UI_Sprites` |

A prior note, `HalfSword_Referans_Dokumani.md` (Turkish), reached the same boundary from the manifest alone; this document adds the binary-side confirmation (Chaos CVars, PhysicsControl strings, pak header analysis) and re-derived counts.

## 7. Things I looked for and did not find
- No game-specific C++ damage, stamina or dismemberment symbols in the exe, so the logic is in Blueprints inside the encrypted pak.
- No readable `.ini` game configs in the install (`Config/` absent), and no `Saved/` logs.
- No plaintext data tables or JSON for weapons/armor stats.

## 8. Remaining unknowns (need the pak contents)
Weapon masses and inertia; friction/restitution per physical material; PD gains and damping per joint; hit-to-damage formula; armor protection numbers and layering rules; dismemberment thresholds and which parts sever; stamina drain/regen; bleed rate and death conditions; AI weights; whether CCD is enabled on weapons; the exact Blueprint graphs.

Options if you want those: read the game in the UE editor-side tooling with a key you obtain legitimately from the developer, or observe behavior empirically in game (measure swing speed vs damage). I stopped short of extracting the encryption key from the executable.
