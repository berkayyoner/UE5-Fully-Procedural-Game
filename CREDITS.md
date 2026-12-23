# Credits

Models used in Aedir that are not our own, with what their licences ask of us.

- **Medieval Pants With Bandage Legs** by Paradoox, from Fab (https://www.fab.com/listings/c3432a9c-b6aa-4b7e-8764-3c940e9f67af), licensed under Creative Commons Attribution (CC BY). Fitted to the body and worn in the game as the Bandaged Trousers (`Aedir/Source/AedirEditor/Scripts/fit_pants.py`).
- **Medieval Old Shoes** by Snigel, from Fab (https://www.fab.com/listings/d9e8b9a5-718e-4385-8d46-f480a2c22b6c), under the Fab Standard License (personal tier). Fitted to the feet and worn as the Leather Shoes (`Aedir/Source/AedirEditor/Scripts/fit_shoes.py`).
- **Male Full Body Ecorche** by Diego Luján García, from Sketchfab (https://sketchfab.com/3d-models/male-full-body-ecorche-ab11ebff89224f03bd75efede1164cf6), licensed under Creative Commons Attribution 4.0 (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/). Changed: posed and fitted under the skin of our body, reduced, its pictures put into one, and weighted to its bones; seen in the game as the muscle in open cuts (`Aedir/Source/AedirEditor/Scripts/anatomy.py`).

## Sounds

- The item, menu, book, journal and event sounds under `Aedir/Content/Aedir/Audio` (played through `Aedir/Source/Aedir/Audio/AedirUISoundTable.cpp`) are made from samples bundled with **FL Studio 2024** by Image-Line (https://www.image-line.com), used under the FL Studio licence inside the user's own production; the samples are not shipped on their own, only processed and mixed into finished game sounds. Packs used (under `FL Studio 2024/Data/Patches/Packs`): **Drums/Kits/Jayce Lewis** (tom direct, overhead and room microphones), **Drums (ModeAudio)/Foley**, **Drums (ModeAudio)/Percussion** (Attack WoodBlock), **Drums/Percussion** (FPC Glass Bell, Ice Crack, Wind Chimes, Wood Hit), **Instruments/Orchestral** (Brass Section, Choir Ahh, Choir Ooh, Strings Section), **Instruments/Guitar/Classical Acoustic**, **SFX** (Anvil, Thunder Sheet, Thunder Tube, Lightning, FX Choir Swell, FX Drone Strings Rev) and **Legacy/FX** (Glass Break). Changed: cut, moved in pitch by at most three semitones, shaped with shelves, layered, placed in a stone room made in code and matched in loudness (made by a scratch script outside the repository). Page, scroll, torch-out and fire-cast sounds have no recording yet and play nothing.

## Textures

- **Fabric 036** and **Fabric 001** from ambientCG (https://ambientcg.com/view?id=Fabric036, https://ambientcg.com/view?id=Fabric001), licensed under Creative Commons Zero (CC0, https://creativecommons.org/publicdomain/zero/1.0/); credit is not required and is given with thanks. Changed: the weave of the first and the creases, mottling and blotches of the second (its threads blurred out) packed into tiling maps; seen in the game as the worn linen of the braies (`Aedir/Content/Aedir/Cloth`, made by `Aedir/Source/AedirEditor/Scripts/linen_textures.py` and `make_linen_material.py`).
