// Puts the player's car back on this object's place when the Reset action is pressed (R, or Y on a gamepad).
// The object needs an Input component with the input set that has the Reset action.
class ResetVehicle : plAngelScriptClass
{
    // The global key of the car's root object.
    plString VehicleKey = "PlayerCar";

    // How far above this object the car is put down.
    float DropHeight = 0.75;

    void OnMsgInputActionTriggered(plMsgInputActionTriggered@ msg)
    {
        if (msg.TriggerState != plTriggerState::Activated || msg.InputAction != "Reset")
            return;

        plGameObject@ car;
        if (!GetWorld().TryGetObjectWithGlobalKey(plTempHashedString(VehicleKey.GetView()), car))
            return;

        plJoltVehicleComponent@ vehicle;
        if (!car.TryGetComponentOfBaseType(@vehicle))
            return;

        const plTransform start = GetOwner().GetGlobalTransform();
        vehicle.Teleport(start.m_vPosition + plVec3(0, 0, DropHeight), start.m_qRotation);
    }
}
