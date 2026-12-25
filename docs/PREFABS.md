# Prefabs

A prefab is an entity with everything below it in a file of its own, `Prefabs/Lamp.prefab`. Scenes, other prefabs and scripts
have any number of **copies** of it. When the prefab changes, all copies change with it, except for what is different about
them.

## Using them

| In the window | Command | |
|---|---|---|
| Right-click an entity, **Prefab > Make Prefab**, or drag it from the Outliner into a folder of the Content Browser | `Prefab.Create` | Writes the file. The entity itself is the first copy |
| Drag the file into the viewport or onto something in the Outliner, or **Put into the Scene** | `Prefab.Place` | Another copy |
| Change anything about a copy | the same as for any entity | Only that copy has it. Details marks what is different |
| The arrow beside a marked value, or right-click it, **Back to the Prefab's** | `Prefab.Revert` | It is as in the prefab again |
| Right-click it, **Apply to the Prefab** | `Prefab.Apply` | The prefab gets it, and so do all copies that say nothing else |
| Double-click the file, or **Open** in Details | `Scene.Open` | The prefab by itself, edited and saved like a scene |
| Right-click a copy, **Prefab > Unpack** | `Prefab.Unpack` | Ordinary entities, which follow nothing any more |

Copies and their parts have a colour of their own in the Outliner. Below the name in Details stands which prefab something
belongs to, and how much is different about the copy: a click on that lists all of it, wherever in the copy it is, to apply
or revert each by itself or everything at once. A component that only the copy has says so, and one that only the prefab has
can be put back there. While the prefab's file is missing nothing can be applied or reverted; unpacking works, so nothing is
lost.

While a prefab is open, **Back to** the scene stands at the top of the viewport and leads to where one was. What is created
or dropped then goes below the prefab's first entity, and a prefab without a sun is lit by one that belongs to nothing.

All of it can be undone, also what `Prefab.Apply` writes into the file. `Prefab.Changes` lists what is different about a
copy.

## What belongs to a copy, and what does not

- **Its name and where it stands and points to** are always the copy's own and never count as different. Its scale does.
- **Everything else** can be different: values, components that were added or taken away, names, parts that were deleted.
- **Each of them by itself.** A copy with another colour gets the prefab's new intensity all the same. So does each script,
  each of its values and each parameter of an Animator. Of other lists each element counts by itself as long as there are as many as in the prefab; a list
  that is longer or shorter is all the copy's own.
- **What is put below a copy or one of its parts** belongs to the scene. `Prefab.Apply` of the whole copy takes it into the
  prefab.
- **Parts stay where they are.** One cannot be moved to another parent or another place in the order: the tree is the
  prefab's. Unpack the copy or open the prefab.
- **References.** One that leads from a part to another leads to that part of the same copy. One that leads out of the copy
  to something in the scene cannot be in a prefab: it stays with the copy when all else is applied, and the answer says so.

`Prefab.Apply` and `Prefab.Revert` take one value (`Component` and `Field`), a component, the name of a part (`Field` is
`Name` and there is no `Component`), a deleted part (`Part`), or with only `Entity` all that is different about it; for a
copy's root that is the whole copy.

Whatever is different about a copy stays so until it is reverted, also when the prefab comes to say the same. A component
that was added to a copy is its own, and stays that if the prefab gets one of its kind too.

The tiles of a map, the shape of a mesh and lines are always one value: whoever changes one tile of a copy has all of its map
for the copy alone.

## Prefabs in prefabs

A prefab can have copies of others, and its first entity can be one itself: a red lamp that is a copy of the lamp and
different in its colour, and that has copies of its own. In a scene all of it is one copy, and what is applied goes into the
outermost prefab: the one that was placed. To change the inner one, open it. A prefab that would contain itself is refused.

## In scripts

```lua
Turret.Values = {
	{"Shot", Kind = "Prefab"},
}

function Turret:Update()
	if Input.Pressed("Fire") then
		local shot = World.Spawn(self.Shot, self.Entity.WorldPosition, self.Entity.WorldRotation)
		shot.Body.Velocity = shot.Forward * 20
	end
end
```

`World.Spawn` takes a prefab, by its path or from a value, and where it goes. Its scripts begin at once. While a game is
played nothing follows its prefab any more: all are ordinary entities.

## In files

`Lamp.prefab` is written like a scene, with `"kind": "Prefab"` and one entity above all others. In a scene there is only the
root of a copy, and only what is different about it:

```json
{
	"id": "5f0c…", "name": "Red lamp", "parent": "91ab…",
	"prefab": "c3d0…",
	"place": {"Position": [1, 0, 3], "Rotation": [0, 0, 0, 1]},
	"changed": {"Transform": {"Scale": [2, 2, 2]}},
	"parts": {
		"77e1…": {
			"name": "Bulb",
			"changed": {"PointLight": {"Color": [1, 0, 0]}},
			"added": {"SoundSource": {…}},
			"removed": ["Collider"]
		}
	},
	"without": ["04bd…"]
}
```

`changed` has the paths of fields as `Component.Set` takes them, for a script's value `List[id of the script].Values[Speed]`,
where null says that it is not set; `parts` and `without` name entities by their ids in the prefab. The entity itself has the
id `id in the prefab XOR key`, and `key` is the id of the copy's root unless the file says otherwise. An entity of the scene
that lies below a part has the copy as its `parent` and the part as `below`.

What cannot be put in its place, because the prefab is missing or has no such part any more, is told when the scene is
opened, kept, and saved again. It counts as soon as the prefab has it again.

A plugin can bring prefabs as well, through an `AssetProvider`: it fills a `Prefab` (`Engine/World/PrefabAsset.h`) with the
same JSON as in a file, with ids that stay the same each time. Copies of it work like any others, but it cannot be opened or
changed.

In code: `Engine/World/Prefab.h` (what a copy is, how it is compared and made), `PrefabBook.h` (reads each prefab once, and
brings copies up to date), `Scene.h` (files), `Editor/Commands/PrefabCommands.cpp`.
