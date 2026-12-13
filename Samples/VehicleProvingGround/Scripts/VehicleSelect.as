// Puts the vehicle you pick on the start pad. Only that vehicle exists: picking another deletes it and spawns the new one.
//
// Pick in the menu (Tab, or X on a gamepad, opens and closes it), or with 1 to 6 on the keyboard. R (Y on a gamepad) puts the
// vehicle back on the start pad. While the menu is open the vehicle holds its brakes, so the arrow keys and the stick move between
// the buttons instead of driving.
//
// This object needs an Input component with the input set that has the Menu, Reset and Select actions, and a child called Menu
// with the UI Canvas: its buttons raise plMsgUiEvent with the vehicle's name, "Reset" or "Close". Each vehicle prefab has a root
// named like the vehicle and a Driver child with the player input; deactivating the Driver takes the controls away.
class VehicleSelect : plAngelScriptClass
{
    // The vehicle on the start pad when the game starts, 1 to 6.
    int Selected = 1;

    // Whether the menu shows when the game starts.
    bool MenuOpen = true;

    void OnSimulationStarted()
    {
        Choose(Selected);
        SetMenuOpen(MenuOpen);
    }

    void Update()
    {
        plStringBuilder sText;
        sText.Set("Driving: ", LabelOf(Selected).GetView(), "\nTab (X on a gamepad): vehicle menu   R (Y): back to the start pad");
        plDebug::DrawInfoText(sText.GetView(), plDebugTextPlacement::TopLeft, "Vehicles", plColor(1, 1, 1, 1));
    }

    void OnMsgInputActionTriggered(plMsgInputActionTriggered@ msg)
    {
        if (msg.TriggerState != plTriggerState::Activated)
            return;

        if (msg.InputAction == "Menu")
            SetMenuOpen(!MenuOpen);
        else if (msg.InputAction == "Reset")
            ResetVehicle();
        else if (msg.InputAction == "Select1")
            Choose(1);
        else if (msg.InputAction == "Select2")
            Choose(2);
        else if (msg.InputAction == "Select3")
            Choose(3);
        else if (msg.InputAction == "Select4")
            Choose(4);
        else if (msg.InputAction == "Select5")
            Choose(5);
        else if (msg.InputAction == "Select6")
            Choose(6);
    }

    void OnMsgUiEvent(plMsgUiEvent@ msg)
    {
        if (msg.Identifier == "Reset")
        {
            ResetVehicle();
        }
        else if (msg.Identifier != "Close")
        {
            for (int i = 1; i <= 6; ++i)
            {
                if (msg.Identifier == NameOf(i).GetView())
                    Choose(i);
            }
        }

        SetMenuOpen(false);
    }

    // The name of the vehicle's root object.
    plString NameOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return "Car";
            case 2: return "Bike";
            case 3: return "Tank";
            case 4: return "Jeep";
            case 5: return "DriftCar";
            case 6: return "Truck";
        }
        return "";
    }

    plString LabelOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return "Car";
            case 2: return "Motorcycle";
            case 3: return "Tank";
            case 4: return "Jeep";
            case 5: return "Drift car";
            case 6: return "Truck";
        }
        return "";
    }

    plString PrefabOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return "{ 3d3abc9a-694f-5c0c-8074-56c2e4295510 }";
            case 2: return "{ f79c1bc9-8f4d-5404-bd81-4382f78ece71 }";
            case 3: return "{ 286581aa-99dc-57db-b743-3537663f0b87 }";
            case 4: return "{ 9e1c2e99-84a0-5216-b86a-ce08e5d22fae }";
            case 5: return "{ 362f1543-1933-5840-9189-448f8b9203c0 }";
            case 6: return "{ f227a083-6193-5477-97e7-6d74150e57b3 }";
        }
        return "";
    }

    // How high above this object the vehicle's root goes, so that its wheels touch down without a drop.
    float HeightOf(int iVehicle)
    {
        switch (iVehicle)
        {
            case 1: return 0.71;
            case 2: return 0.66;
            case 3: return 0.60;
            case 4: return 0.76;
            case 5: return 0.71;
            case 6: return 0.78;
        }
        return 1;
    }

    plGameObject@ FindVehicle()
    {
        plGameObject@ vehicle;
        if (!GetWorld().TryGetObjectWithGlobalKey(plTempHashedString("DrivenVehicle"), vehicle))
            return null;
        return vehicle;
    }

    void Choose(int iVehicle)
    {
        if (iVehicle < 1 || iVehicle > 6)
            return;

        plGameObject@ old = FindVehicle();
        if (old !is null)
        {
            // Picking the vehicle you drive puts it back on the start pad.
            if (iVehicle == Selected)
            {
                ResetVehicle();
                return;
            }

            // The old vehicle is deleted at the end of the frame; its key goes now, so that the new one can take it.
            old.SetGlobalKey("");
            GetWorld().DeleteObjectDelayed(old.GetHandle());
        }

        Selected = iVehicle;

        // Spawned under this object to find it by name, then detached: it drives on its own.
        plPrefabs::SpawnPrefabAsChild(PrefabOf(iVehicle).GetView(), GetOwner(), plTransform(plVec3(0, 0, HeightOf(iVehicle))));

        plGameObject@ vehicle = GetOwner().FindChildByName(plTempHashedString(NameOf(iVehicle).GetView()), false);
        if (vehicle is null)
            return;

        vehicle.SetGlobalKey("DrivenVehicle");
        GetOwner().DetachChild(vehicle.GetHandle());

        SetDriving(!MenuOpen);
    }

    void SetMenuOpen(bool bOpen)
    {
        MenuOpen = bOpen;

        plGameObject@ menu = GetOwner().FindChildByName(plTempHashedString("Menu"), false);
        if (menu !is null)
            menu.SetActiveFlag(bOpen);

        SetDriving(!bOpen);
    }

    void SetDriving(bool bDriving)
    {
        plGameObject@ vehicle = FindVehicle();
        if (vehicle is null)
            return;

        plGameObject@ driver = vehicle.FindChildByName(plTempHashedString("Driver"), false);
        if (driver !is null)
            driver.SetActiveFlag(bDriving);

        // Deactivating the player input lets go of every input; the vehicle holds its brakes instead.
        plJoltVehicleComponent@ component;
        if (!bDriving && vehicle.TryGetComponentOfBaseType(@component))
            component.SetDriverInput(0, 0, 1, 1);
    }

    void ResetVehicle()
    {
        plGameObject@ vehicle = FindVehicle();
        if (vehicle is null)
            return;

        plJoltVehicleComponent@ component;
        if (!vehicle.TryGetComponentOfBaseType(@component))
            return;

        const plTransform pad = GetOwner().GetGlobalTransform();
        component.Teleport(pad.m_vPosition + plVec3(0, 0, HeightOf(Selected)), pad.m_qRotation);
    }
}
