# Jolt Vehicles

Cars, trucks, motorcycles and tracked vehicles built on Jolt's vehicle constraint: wheels with suspension and tyre grip,
an engine, a gearbox, differentials and anti-roll bars. A vehicle is made of ordinary objects, so it works in prefabs,
scenes and scripts like any other physics object.

| Component | Goes on | Does |
| --- | --- | --- |
| **Jolt Wheeled Vehicle** (`plJoltWheeledVehicleComponent`) | The chassis object | A car or truck: engine, gearbox, drivetrain, telemetry |
| **Jolt Motorcycle** (`plJoltMotorcycleComponent`) | The chassis object | A two-wheeler that balances and leans into turns. Everything the wheeled vehicle has, plus the lean settings |
| **Jolt Tracked Vehicle** (`plJoltTrackedVehicleComponent`) | The chassis object | A tank: the wheels on each side form a track, steering slows one track, and with no throttle it turns on the spot |
| **Jolt Vehicle Wheel** (`plJoltVehicleWheelComponent`) | One child object per wheel | Wheel size, suspension, steering, brakes, grip |
| **Jolt Vehicle Player Input** (`plJoltVehiclePlayerInputComponent`) | The chassis object, or an object under it | Turns input actions into driver input |

A ready-made car is in the package: `Prefabs/Vehicles/JoltCar.plPrefab`. The **Vehicle Proving Ground** sample
(`Samples/VehicleProvingGround`) is a test track with six vehicles (a car, a motorcycle, a tank, an off-road jeep, a
drift car and a truck), chase cameras, and a menu whose script spawns the vehicle you pick.

## Building a vehicle

1. Create the chassis object. Its +X axis is forward and +Z is up.
2. Add a **Jolt Dynamic Actor** and set its mass (for example 1300 kg for a car). Turn on **Custom Center Of Mass** and
   put the centre of mass low, about at the height of the wheel centres. A high centre of mass makes the vehicle roll over.
3. Add collision shapes for the body, on the chassis or on child objects.
4. Add a **Jolt Wheeled Vehicle** to the chassis.
5. For each wheel, create a child object and add a **Jolt Vehicle Wheel**. Put the object where the wheel centre is
   when the suspension is fully extended (wheel hanging down). Its own child objects are the wheel's look, such as a
   tyre mesh; the vehicle turns, raises and spins the wheel object, and they move with it.
6. To drive it with the keyboard or a gamepad, add a **Jolt Vehicle Player Input** and an **Input** component, and
   create the input actions (see below). From script or AI, call `SetDriverInput` instead.

The vehicle finds its wheels among the chassis's child objects (at any depth) when the simulation starts. It stops at
a child object that has its own vehicle, so a trailer under a truck keeps its own wheels.

Wheels on about the same position along the forward axis form an axle, numbered from the front (axle 0). Set **Axle**
on a wheel to choose its axle yourself. A wheel on the left (−Y) and one on the right (+Y) of the same axle share a
differential and an anti-roll bar.

## Jolt Wheeled Vehicle

### Chassis

| Property | Default | Meaning |
| --- | --- | --- |
| Max Pitch Roll | 60° | How far the chassis may tilt before the vehicle stops it. 180° turns the limit off |
| Wheel Collision | Cylinder | How wheels find the ground: **Ray** (fastest, one ray down the suspension), **Sphere** (a sphere cast) or **Cylinder** (the wheel's true shape; best on kerbs and steps) |
| Wheel Collision Layer | Default | The collision layer the wheels test against. Bodies on layers that do not collide with it are driven through |

The wheels never hit the vehicle's own chassis, or any body with the same object filter ID, and they ignore triggers.

### Engine

| Property | Default | Meaning |
| --- | --- | --- |
| Max Torque | 500 Nm | The engine's peak torque |
| Min RPM / Max RPM | 1000 / 6000 | Idle and red line |
| Torque Curve | empty | Points (x = engine speed as a fraction of Max RPM, y = fraction of Max Torque). Empty uses Jolt's default curve |
| Engine Inertia | 0.5 kg m² | How quickly the engine revs up |
| Engine Angular Damping | 0.2 | Engine friction |

### Gearbox

| Property | Default | Meaning |
| --- | --- | --- |
| Automatic | on | The gearbox shifts by itself. Turn it off to shift with `ShiftUp`, `ShiftDown` and `SetGear` |
| Gear Ratios | 2.66, 1.78, 1.3, 1.0, 0.74 | One entry per forward gear |
| Reverse Gear Ratios | −2.9 | One entry per reverse gear (negative) |
| Shift Up RPM / Shift Down RPM | 4000 / 2000 | Automatic only: when it changes gear |
| Switch Time | 0.5 s | Automatic only: how long a gear change takes |
| Clutch Release Time | 0.3 s | Automatic only: how long the clutch takes to engage after a change |
| Switch Latency | 0.5 s | Automatic only: the least time between two changes |
| Clutch Strength | 10 | How strongly the clutch couples the engine to the wheels |

The automatic-only properties are hidden in the editor while **Automatic** is off.

### Drivetrain and stability

| Property | Default | Meaning |
| --- | --- | --- |
| Differential Ratio | 3.42 | The final drive ratio |
| Limited Slip Ratio | 1.4 | Between the two wheels of an axle: the largest speed ratio before torque goes to the slower wheel. A large value is an open differential |
| Axle Limited Slip Ratio | 1.4 | The same between driven axles |
| Axle Torque Shares | empty | How the torque splits between the driven axles, front first. Empty or missing entries share evenly |
| Anti Roll Stiffness | 1000 N/m | The anti-roll bar on every axle with a left and a right wheel. 0 turns them off |

Which wheels are driven is set on the wheels (**Driven**). A vehicle whose wheels are all undriven logs a warning and
only rolls.

### Telemetry

| Property | Default | Meaning |
| --- | --- | --- |
| Publish Parameters | on | After each physics step, sends the values below as `plMsgSetFloatParameter` to the chassis object and everything under it, so a sound or effect component under the car can follow them |
| Write To Blackboard | off | Also writes the values into the nearest **Blackboard** component |
| Blackboard Name | empty | Shown when Write To Blackboard is on: the name of the blackboard to write to. Empty uses the nearest one on the chassis or above it |
| Skid Slip | 0.3 | The wheel slip above which the vehicle counts as skidding |

| Parameter | Value |
| --- | --- |
| `Vehicle.Speed` | Speed along the forward axis, m/s (negative when reversing) |
| `Vehicle.RPM` | Engine speed |
| `Vehicle.RPMNormalized` | Engine speed from 0 (idle) to 1 (Max RPM) |
| `Vehicle.Throttle` | The forward input, −1 to 1 |
| `Vehicle.Gear` | The current gear (negative for reverse, 0 for neutral) |
| `Vehicle.Slip` | The largest slip over the wheels on the ground |

The vehicle also sends these `plMsgGenericEvent` messages to its object:

| Event | When |
| --- | --- |
| `Vehicle.GearChanged` | The gear changed |
| `Vehicle.WheelLanded` | A wheel touched the ground after at least 0.2 s in the air |
| `Vehicle.SkidStart` / `Vehicle.SkidEnd` | The largest slip went above Skid Slip / dropped below 70 % of it |

All messages are sent on the main thread after the physics step, never from inside the simulation.

### Script functions

| Function | Does |
| --- | --- |
| `SetDriverInput(forward, right, brake, handbrake)` | Forward −1..1 (negative drives backwards), right −1..1, brake and handbrake 0..1. The values stay until changed |
| `GetForwardInput()`, `GetRightInput()`, `GetBrakeInput()`, `GetHandbrakeInput()` | The current input |
| `GetSpeed()` | Speed along the forward axis, m/s |
| `GetEngineRPM()`, `GetCurrentGear()`, `GetClutchFriction()`, `IsSwitchingGear()` | Engine and gearbox state |
| `ShiftUp()`, `ShiftDown()`, `SetGear(gear)` | Manual gearbox only. Gears go from −(number of reverse gears) through 0 (neutral) to the number of forward gears |
| `GetWheelCount()` | The number of wheels |
| `IsWheelInContact(i)`, `GetWheelSuspensionCompression(i)`, `GetWheelSlip(i)`, `GetWheelAngularVelocity(i)`, `GetWheelContactFriction(i)` | Per wheel, in the vehicle's wheel order (by axle, left first) |
| `GetMaxSlip()` | The largest slip over the wheels on the ground |
| `Teleport(position, rotation)` | Moves the vehicle and stops it: velocity, wheel spin, engine speed and gear start from rest. Use it to reset a vehicle; moving the object does not move a dynamic actor |
| `RecreateVehicle()` | Builds the vehicle again from its current properties. Needed after changing vehicle or wheel properties while the game runs |
| `DestroyVehicle()` | Removes the vehicle; the chassis carries on as a plain body |
| `IsVehicleCreated()` | Whether the vehicle exists |

The vehicle also handles `plMsgVehicleDriverInput` (Forward, Right, Brake, Handbrake), which does the same as
`SetDriverInput`.

## Jolt Motorcycle

Set up like a wheeled vehicle, with two wheels on the chassis's centre line (y = 0): a front wheel that steers (a Max
Steer Angle) and is not driven, and a driven rear wheel. A motorcycle with another number of wheels logs a warning.

Jolt's lean controller keeps the motorcycle upright when it stands and leans it into a turn as far as speed and
steering need. It also limits the steering at speed so that a turn never asks for more lean than Max Lean Angle.

| Property | Default | Meaning |
| --- | --- | --- |
| Max Lean Angle | 45° | The most the motorcycle leans in a turn |
| Lean Spring Constant | 5000 | How strongly the controller pulls the motorcycle to the lean it wants |
| Lean Spring Damping | 1000 | How strongly it damps the lean. Each physics step uses at most half of roll inertia ÷ step time, the most that stays stable, so a light or narrow chassis gets less than this |
| Lean Smoothing | 0.8 | How much the wanted lean is smoothed from step to step (0 none, towards 1 very smooth) |

`GetLeanAngleDegrees()` returns the current lean (positive to the right), and the telemetry adds `Vehicle.Lean`.

For a road bike: about 240 kg with the centre of mass well below the seat, Max Torque 150 Nm up to 10000 RPM, six gears
(2.27, 1.63, 1.3, 1.09, 0.96, 0.88), Differential Ratio 4.8 and Clutch Strength 2. The sample's `Bike.plPrefab` is set
up like this.

The drivetrain properties that need a left and a right wheel (Limited Slip Ratio, Anti Roll Stiffness) are hidden in the
editor.

## Jolt Tracked Vehicle

Set up like a wheeled vehicle, with road wheels on both sides of the chassis. The wheels on the left (−Y) form the left
track and those on the right the right track. On each side the rearmost wheel with **Driven** ticked drives the track
(the rearmost wheel when none is ticked); the other wheels carry the load and follow. A tracked vehicle without wheels
on both sides logs an error and is not created.

The engine, gearbox and Differential Ratio (here the ratio of each track's drive) are those of the wheeled vehicle.
Steering slows the track on the inside of the turn. With the throttle below Pivot Threshold and some steering, the
tracks run in opposite directions and the vehicle turns on the spot. Max Steer Angle on the wheels is not used.

| Property | Default | Meaning |
| --- | --- | --- |
| Track Inertia | 10 kg m² | How hard a track is to get moving |
| Track Angular Damping | 0.5 | Track friction |
| Track Brake Torque | 15000 Nm | The brake on each track at full brake (the handbrake brakes the same) |
| Steer Strength | 0.8 | How much full steering slows the inner track: 0 not at all, 0.95 almost to a stop |
| Pivot Threshold | 0.1 | Below this much throttle, steering turns the vehicle on the spot |

`GetLeftTrackSpeed()` and `GetRightTrackSpeed()` return the track speeds in m/s, and the telemetry adds
`Vehicle.LeftTrackSpeed` and `Vehicle.RightTrackSpeed`. Tracks report no tyre slip.

A tank of about 5000 kg drives well with Max Torque 1400 Nm up to 3500 RPM, gears 4, 3, 2, 1, one reverse gear of 2 and
Differential Ratio 6, as the sample's `Tank.plPrefab` has. The differential and anti-roll properties are hidden in the
editor.

## Jolt Vehicle Wheel

| Group | Property | Default | Meaning |
| --- | --- | --- | --- |
| Wheel | Radius / Width | 0.35 m / 0.25 m | The wheel's size; also the shape the wheel collision uses |
| | Inertia | 0.9 kg m² | How hard the wheel is to spin up |
| | Angular Damping | 0.2 | Rolling resistance |
| | Axle | −1 | −1 finds the axle from the wheel's position; 0 and up chooses it |
| Suspension | Min Length / Max Length | 0.3 m / 0.5 m | The suspension's travel: the wheel moves up from its authored position by at most Max Length − Min Length |
| | Preload | 0 m | Extra compression the spring starts with |
| | Frequency | 1.5 Hz | Spring stiffness, as the frequency the vehicle bounces at. 1–2 Hz for cars, higher for race cars |
| | Damping | 0.5 | 0 bounces forever, 1 stops without overshoot |
| Steering and Drive | Max Steer Angle | 0° | How far full steering turns this wheel. 0 for wheels that do not steer |
| | Driven | on | Whether the engine drives this wheel |
| Brakes | Brake Torque | 1500 Nm | The brake at full brake input |
| | Handbrake Torque | 0 Nm | The handbrake at full handbrake input; usually only on rear wheels |
| Tyre | Longitudinal Grip / Lateral Grip | 1 / 1 | Scale the tyre's grip forwards and sideways |

The grip of a tyre combines with the friction of the surface under it: `sqrt(tyre grip × surface friction)`, Jolt's
default rule. The surface comes from the ground's sub-shape, so a mesh or heightfield with several surfaces works.

In the editor, a wheel shows its size as a cylinder and its suspension travel as a line.

## Jolt Vehicle Player Input

Reads input actions through an **Input** component on its own object or an object above it, and drives the vehicle
on its own object or the nearest one above it.

To take the controls away from the player for a while (a menu, a cutscene, a parked vehicle), put the Player Input and
the Input component on a child object of the vehicle (the sample calls it `Driver`) and deactivate that object. The
Player Input then lets go of every input; call `SetDriverInput(0, 0, 1, 1)` afterwards to leave the vehicle with its
brakes on. Keep the chase camera on another child, so that it stays.

| Property | Default | Meaning |
| --- | --- | --- |
| Throttle / Brake / Steer Left / Steer Right / Handbrake / Shift Up / Shift Down Action | Throttle, Brake, SteerLeft, SteerRight, Handbrake, ShiftUp, ShiftDown | The input action names |
| Dead Zone | 0.05 | Input below this is ignored; above it the input is rescaled to start at 0 |
| Steer Speed | 4 /s | How fast the steering turns towards the input |
| Steer Return Speed | 6 /s | How fast the steering returns to the centre |
| Auto Reverse | on | Brake while standing still drives backwards, and throttle while rolling backwards brakes |

With a manual gearbox the pedals pass through as they are and the shift actions change gear.

An input configuration with these actions (`RuntimeConfigs/InputConfig.ddl`):

```
InputAction
{
	string %Set{"Default"}
	string %Action{"Throttle"}
	bool %TimeScale{false}
	Slot { string %Key{"keyboard_w"} float %Scale{1} }
	Slot { string %Key{"controller0_right_trigger"} float %Scale{1} }
}
```

The sample's `InputConfig.ddl` has all of them, for keyboard and gamepad.

## Debugging

- `Jolt.DebugDraw.Vehicles 1` draws each vehicle's wheels, suspension and contacts, and a text panel next to it with
  speed, RPM, gear and per-wheel compression, slip and load.
- `Jolt.DebugDraw.Constraints` shows the vehicle with the other constraints.
- `Jolt.Vehicles.DebugThrottle 0.5` drives every vehicle at that throttle instead of its own input, and
  `Jolt.Vehicles.DebugSteer` steers them (−1 left to 1 right). Useful for trying a scene, or for automated runs, without
  input. Set the throttle back to 0 to hand control back.
- A vehicle that is not created logs why: no Jolt Dynamic Actor (or a kinematic one), no shapes, no wheels, or a wheel
  with a zero size or a Max Length not above its Min Length.

## Notes

- Vehicle and wheel properties are read when the vehicle is created. To change them while the game runs, change them
  and call `RecreateVehicle()`.
- A vehicle steps with the physics, so how it drives depends on the physics step, not on the frame rate. With the default
  **SemiFixed** stepping, frames faster than the fixed rate are simulated as one shorter step each, and Jolt's tyre model
  behaves differently at short steps: the same car covers about 53 m in 5 s of full throttle at 60 Hz and about 63 m at
  144 Hz, because spinning wheels settle at short steps and the automatic gearbox shifts later. For handling that is the
  same at every frame rate, set **Stepping Mode** to **Fixed** in the Jolt Settings component.
- A vehicle at rest may go to sleep with its body. Driver input wakes it.
