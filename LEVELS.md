# Editing levels

Run `./run --editor` from the project root. The editor opens the complete scene selected by `scene.file` in `config/game.toml`. Scene 0001 contains the overworld and its linked caves. Scene 0002 is the gray test surface.

Choose a saved scene from the top-left dropdown or click **Open**. Switching scenes prompts before discarding edits. **Save** updates the current scene. **Save as** copies it and all its levels to the first unused scene number. **New** starts an empty grassland with the current asset catalog and takes the first free number when saved. Set `scene.file` in `config/game.toml` to the new path to launch it with `./run`. The bottom bar shows the filename, an asterisk for unsaved changes, and the current level number.

## Editor controls and shortcuts

Choose **Select / move**, then click and drag an object marker to reposition it. Cave return markers stay fixed. Scroll long dropdowns with the wheel or drag the scrollbar. Press **Esc** or click outside a menu to close it.

| Control | Action |
| --- | --- |
| Level dropdown | Switch levels while keeping all edits. The list marks the start surface with an asterisk. |
| Middle drag / wheel | Pan / zoom under the pointer |
| Left drag | Paint with the selected brush |
| Shift + drag | Fill the area between two corners on release. Use left drag to paint or right drag to erase. |
| Brush dropdown | Choose a width of 1, 3, 5, 7, 9, or 11 cells |
| Right click or drag | Erase terrain with a terrain tool. Right-click an object with Select or an object tool to remove it. |
| E | Pick the object or terrain under the pointer |
| Select / move | Click a marker to show its rotation, scale and other controls. Choose tree, rock, flower and skeleton variants from the dropdown before placing or after selecting an object. |
| Ctrl+Z / Ctrl+Y | Undo / redo up to 20 edits |
| Ctrl+S | Save |
| F5 / Playtest | Play unsaved changes from the current surface or the surface linked to the selected cave |
| Esc | In playtest, close the current panel or open the menu. Gameplay continues while the menu is open. Choose **Exit** to return to the editor. In the editor, exit or dismiss a prompt. |

## Editing the hand-built cave

Cave 0002 uses one continuous mesh. Its entrance descends to a fork around a central ridge. Both routes lead to the far chambers. In the editor, lighter floor marks higher ground. Place or move skeletons and props here as usual. The terrain brushes are hidden for this level.

Edit the outline, ridges, floor grades, and torch locations in `tools/cavern.py`. The entrance is at the origin, and positive depth in the drawing corresponds to negative Z in the game. Keep the mouth level with the surface. Run `cmake --build build --target regenerate_cavern` with Blender installed, then `./run --editor` to inspect the changes. This target rebuilds only `assets/models/cavern_0002.glb`. Save and playtest to check placements against the new floor.

The floor uses half-unit quads. The first UV component tags dirt as 0, rock as 1, and each torch as 2 or above. The second carries the local floor elevation for lighting. Collision, navigation, and placement previews use the dirt geometry with solid rock footprints removed. Loose rubble below 0.35 units stays walkable. **Save as** copies the placements and retains the same mesh reference.

## Adding a modular cave

1. On a surface, choose **Entrance** and leave **New cave** selected. Each click places an arch and creates its own linked cave. Undo removes both together. The marker line points into the cave. Approach from the opposite side.
2. Choose the cave in the level dropdown, or use **Select / move**, click the arch, and choose **Edit cave**. The cave starts with one central passage and a fixed return marker. You can save or playtest it immediately.
3. Expand from the entrance by painting connected passages and rooms below the first row. Lighter areas show walkable floor. Red outlines indicate invalid placements or missing links.
4. Choose **Skeleton** and pick equipment from the dropdown. **Sword**, **Sword + shield**, **Mace**, and **Mace + shield** use melee attacks. **Mage** uses ranged spells and appears as a turquoise marker. Each mage randomly walks or levitates for its lifetime. Both move at the same speed.

Moving or rotating an entrance moves both ends together. **+ Cave** lets you design a cave first. Link it to a surface or remove it before saving or playtesting.

## Removing and reusing a cave

With **Select / move** or an object tool, right-click the entrance on the surface or the return marker inside the cave. This removes the arch, severs the link, and takes the cave out of the level list. **Ctrl+Z** restores them together.

Save to keep the layout and its placements available in this scene. To reuse it even after reopening, choose **Entrance** on a surface, select the cave number instead of **New cave**, and click to place the arch. Finish any disconnected rooms or invalid placements before saving the reconnected cave.

## Files

The editor writes versioned, little-endian files. Keep both `assets/scenes/` and `assets/levels/` under version control. The canonical reader and writer are in `src/level.c`.

- A `.scene` stores the model catalog, starting surface ID, level IDs, and links between pairs of level and object IDs. Scenes with detached layouts use version 4, which appends a count and list of detached cave IDs.
- A `.level` stores the ID, type, side length, cell size, object count, terrain definition, and placement records. Version 1 uses row-major 16-bit cell values. Version 2 uses a 128-byte, null-terminated model path for a hand-built interior. Columns run toward +X and rows toward −Z. The default surface has 512 × 512 half-unit cells centered at the origin. The default cave has 9 × 9 nine-unit cells relative to its arch.
- Surface values are 0 empty, 1 grass, 2 path, 3 stone, and 4 gray. Cave values are 0 empty, 1 passage, and 2 room.
- `build/cache/` contains disposable generated data. Deleting it causes a fresh bake on the next play or save. Static shadow textures are built on the GPU at scene load.

Run `./run --check` without a display to check the configured scene, binary structure, placements, links, model headers, and asset paths. Playtest also checks cave spawns against the floor geometry.
