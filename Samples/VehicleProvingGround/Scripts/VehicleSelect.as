// Hands the camera and the controls to one of the vehicles parked on the start pad: 1 to 5 on the keyboard, or left and
// right on the D-pad. R (Y on a gamepad) puts the vehicle you drive back on its place.
//
// Each vehicle's root object has a global key and a Driver child with the player input and the chase camera. The vehicles you do
// not drive have their Driver object deactivated and their brakes on. This object needs an Input component with the input set
// that has the Select, NextVehicle, PreviousVehicle and Reset actions.
class VehicleSelect : plAngelScriptClass
{
    // The vehicle you drive, 1 to 5.
    int Selected = 1;

    void OnSimulationStarted()
    {
        Select(Selected);
    }

    void Update()
    {
        const plString sName = NameOf(Selected);
        plStringBuilder sText;
        sText.Set("1 Car   2 Bike   3 Tank   4 Jeep   5 DriftCar   (D-pad: next / previous, R: reset)\nDriving: ", sName.GetView());
        plDebug::DrawInfoText(sText.GetView(), plDebugTextPlacement::TopLeft, "Vehicles", plColor(1, 1, 1, 1));
    }

    void OnMsgInputActionTriggered(plMsgInputActionTriggered@ msg)
    {
        if (msg.TriggerState != plTriggerState::Activated)
            return;

        if (msg.InputAction == "Reset")
            ResetSelected();
        else if (msg.InputAction == "Select1")
            Select(1);
        else if (msg.InputAction == "Select2")
            Select(2);
        else if (msg.InputAction == "Select3")
            Select(3);
        else if (msg.InputAction == "Select4")
            Select(4);
        else if (msg.InputAction == "Select5")
            Select(5);
        else if (msg.InputAction == "NextVehicle")
            Select(Selected % 5 + 1);
        else if (msg.InputAction == "PreviousVehicle")
            Select((Selected + 3) % 5 + 1);
    }

    plString KeyOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return "Car";
            case 2: return "Bike";
            case 3: return "Tank";
            case 4: return "Jeep";
            case 5: return "DriftCar";
        }
        return "";
    }

    plString NameOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return "Car";
            case 2: return "Bike";
            case 3: return "Tank";
            case 4: return "Jeep";
            case 5: return "DriftCar";
        }
        return "";
    }

    // Where the vehicle's root goes, relative to this object: its place in the row, high enough for its wheels to touch down.
    plVec3 PlaceOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return plVec3(0, 0.0, 0.71);
            case 2: return plVec3(0, -7.0, 0.66);
            case 3: return plVec3(0, -14.5, 0.60);
            case 4: return plVec3(0, 7.0, 0.76);
            case 5: return plVec3(0, 14.0, 0.71);
        }
        return plVec3(0, 0, 1);
    }

    plGameObject@ FindVehicle(int iVehicle)
    {
        const plString sKey = KeyOf(iVehicle);
        plGameObject@ vehicle;
        if (!GetWorld().TryGetObjectWithGlobalKey(plTempHashedString(sKey.GetView()), vehicle))
            return null;
        return vehicle;
    }

    void Select(int iVehicle)
    {
        Selected = iVehicle;

        // Park the others first, so only one chase camera is ever active.
        for (int i = 1; i <= 5; ++i)
        {
            if (i != iVehicle)
                SetDriving(i, false);
        }

        SetDriving(iVehicle, true);
    }

    void SetDriving(int iVehicle, bool bDriving)
    {
        plGameObject@ vehicle = FindVehicle(iVehicle);
        if (vehicle is null)
            return;

        plGameObject@ driver = vehicle.FindChildByName(plTempHashedString("Driver"), false);
        if (driver !is null)
            driver.SetActiveFlag(bDriving);

        // Deactivating the player input lets go of every input; a parked vehicle holds its brakes instead.
        plJoltVehicleComponent@ component;
        if (!bDriving && vehicle.TryGetComponentOfBaseType(@component))
            component.SetDriverInput(0, 0, 1, 1);
    }

    void ResetSelected()
    {
        plGameObject@ vehicle = FindVehicle(Selected);
        if (vehicle is null)
            return;

        plJoltVehicleComponent@ component;
        if (!vehicle.TryGetComponentOfBaseType(@component))
            return;

        const plTransform pad = GetOwner().GetGlobalTransform();
        component.Teleport(pad.m_vPosition + PlaceOf(Selected), pad.m_qRotation);
    }
}
