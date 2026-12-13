# Vehicle Proving Ground

A test track for the Jolt vehicle components: six vehicles with chase cameras, picked from a menu, and areas that test
acceleration, braking, steering, suspension and grip. Everything is built from engine primitives and prototype
materials, so the sample has no third-party assets.

Open this folder as a project in the editor, open `Scenes/ProvingGround.plScene` and use **Play the Game** (or run the
scene in the Player).

## The vehicles

The game starts with the car on the yellow start pad and the vehicle menu open. Pick a vehicle with the mouse, or with
the arrow keys and Enter (the D-pad and A on a gamepad). Only the vehicle you drive exists: picking another deletes it
and puts the new one on the start pad, facing +X.

| Key | Vehicle | What it is |
| --- | --- | --- |
| 1 | **Car** | 1300 kg, all-wheel drive, 500 Nm |
| 2 | **Motorcycle** | 240 kg (**Jolt Motorcycle**): balances by itself and leans into turns |
| 3 | **Tank** | 5000 kg on six road wheels a side (**Jolt Tracked Vehicle**). Steer with no throttle to turn on the spot |
| 4 | **Jeep** | 1800 kg off-roader: long, soft suspension, big wheels, all-wheel drive. For the bumps, the ramp and the grass |
| 5 | **Drift car** | 1250 kg, rear-wheel drive, 650 Nm, a locked differential, 45° of steering and less grip at the back. Kick the tail out with the handbrake |
| 6 | **Truck** | 3500 kg, rear-wheel drive, 1100 Nm |

## Controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Throttle | W or Up | Right trigger |
| Brake, and reverse once stopped | S or Down | Left trigger |
| Steer | A / D or Left / Right | Left stick |
| Handbrake | Space | A |
| Shift up / down (manual gearbox only) | E / Q | Right / left shoulder |
| Open or close the vehicle menu | Tab | X |
| Drive another vehicle without the menu | 1 to 6 | |
| Put the vehicle back on the start pad | R | Y |

While the menu is open the vehicle holds its brakes, so the arrow keys and the stick move between the buttons; B on a
gamepad closes it. The vehicle you drive is shown at the top left. Every vehicle has an automatic gearbox. To try the
manual one, turn off **Automatic** on the vehicle component of its prefab.

## What is on the track

The start pad is at the origin, in line with the straight.

| Area | Where | What it shows |
| --- | --- | --- |
| **Straight** | Ahead, 200 m, with a white marker every 50 m | Acceleration, gear changes, top speed and braking distance |
| **Slalom** | 25 m to the right, cones every 15 m | Steering response and body roll. The cones are dynamic and can be knocked over |
| **Speed bumps** | 25 m to the left, ten 12 cm bumps | Suspension travel and damping |
| **Ramp** | 45 m to the left, 12° up to a 2 m deck and down again | Suspension limits on landing and the WheelLanded event |
| **Banked hairpin** | At the end of the straight, turning right, banked 12° | Cornering load on the outer wheels and the anti-roll bars |
| **Grass and ice** | 80 m to the left | Surface friction: the same car on Grass (0.6) and Ice (0.05) next to the Asphalt (1.0) of the rest of the track |

## How it is built

- `Prefabs/Car.plPrefab`: the root object, called `Car`, carries the **Jolt Dynamic Actor** (1300 kg, centre of mass
  lowered to the axle height) and the **Jolt Wheeled Vehicle**. The body and cabin are box shapes on child objects.
  Each wheel is a child object with a **Jolt Vehicle Wheel** component and a cylinder mesh under it, which the vehicle
  turns and spins.
- The `Driver` child object has the **Jolt Vehicle Player Input** and an **Input** component for the `Default` input
  set. Deactivating it takes the controls away. The `ChaseCamera` child has a Main View **Camera**, a **Camera
  Director** with Damping and FOV Kick modifiers, and a **Third Person View** that follows the vehicle (6 m behind,
  position lag 0.12 s, recentres after 1 s).
- `Prefabs/Bike.plPrefab`, `Tank.plPrefab`, `Jeep.plPrefab`, `DriftCar.plPrefab` and `Truck.plPrefab`: the same
  structure with a **Jolt Motorcycle**, a **Jolt Tracked Vehicle** and three tunings of the **Jolt Wheeled Vehicle**.
- `UI/VehicleMenu.plUiDocumentAsset`: the menu, a **UI Document** with a button per vehicle, Reset and Close. Each
  button's Click Event is the name of what it picks. The start pad's `Menu` child shows it with a **UI Canvas**
  (scaled to the window height); the texts use the debug font.
- `Scripts/VehicleSelect.as`: an AngelScript component on the start pad. When the game starts, it spawns the car. On a
  menu button's event or 1 to 6 it deletes the vehicle you drive and spawns the chosen prefab on the start pad
  (`plPrefabs::SpawnPrefabAsChild`, then detached); the new vehicle gets the global key `DrivenVehicle`, which is how
  the script finds it. While the menu is open it deactivates the vehicle's `Driver` and puts the brakes on. On
  **Reset** it calls `Teleport`, which stops the vehicle and puts it back on the start pad.
- `Surfaces/`: Asphalt, Grass and Ice. The ground, ramps, bumps and hairpin are static actors with box shapes and the
  Asphalt surface. The vehicle combines each tyre's grip with the friction of the surface under it.
- `RuntimeConfigs/InputConfig.ddl`: the input actions in the table above. `RuntimeConfigs/Window.ddl` shows the mouse
  cursor for the menu.

The project lists four packages: plasma.jolt, plasma.cameras (the chase cameras), plasma.angelscript (the selection
script) and plasma.gameui (the menu; its runtime is part of the engine). The editor offers to install them when the
project opens.

## Regenerating

The sample is generated by `Tools/GenerateSample.py` from the engine's `Data/Base`:

```
python Samples/VehicleProvingGround/Tools/GenerateSample.py <engine checkout>
```

Asset GUIDs are fixed, so regenerating keeps every reference valid. The script also writes the package's template
prefab, `Assets/Prefabs/Vehicles/JoltCar.plPrefab`. The files are written the way hand-authored assets are; to change
one in the editor, open and save it once.

To cook the sample headlessly with local package builds, build plasma.jolt, plasma.cameras, plasma.angelscript and
plasma.gameui against the same engine build, close any editor that has the sample open, then run:

```
powershell -File Samples\VehicleProvingGround\Tools\Cook.ps1 -Sdk <engine checkout> -Cameras <plasma.cameras checkout> -AngelScript <plasma.angelscript checkout> -GameUi <plasma.gameui checkout>
```
