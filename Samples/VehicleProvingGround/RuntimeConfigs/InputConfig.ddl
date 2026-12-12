InputAction
{
	string %Set{"Default"}
	string %Action{"Throttle"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_w"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"keyboard_up"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_right_trigger"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"Brake"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_s"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"keyboard_down"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_left_trigger"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"SteerLeft"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_a"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"keyboard_left"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_leftstick_negx"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"SteerRight"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_d"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"keyboard_right"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_leftstick_posx"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"Handbrake"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_space"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_button_a"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"ShiftUp"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_e"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_right_shoulder"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"ShiftDown"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_q"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_left_shoulder"}
		float %Scale{1}
	}
}
InputAction
{
	string %Set{"Default"}
	string %Action{"Reset"}
	bool %TimeScale{false}
	Slot
	{
		string %Key{"keyboard_r"}
		float %Scale{1}
	}
	Slot
	{
		string %Key{"controller0_button_y"}
		float %Scale{1}
	}
}
