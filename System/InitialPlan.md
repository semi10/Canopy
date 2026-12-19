This is brand new project and not based on any other previous work.

I do want you to take the planning approach of /home/semion/Documents/Projects/DetectorSim/FW review the CLAUDE.md file and the related files to understand what I mean. The main distinction compared to the DetectorSim project this project put less emphasis on my learning path and more on the actual implementation of the project.

The project comprises of 2 main parts (can be treated as separate projects which will work together in the end) the actual firmware for "M5Stack NanoC6 Dev Kit" and the PC host .exe program which speaks with the NanoC6 (I'll call it C6 from now on...) via Bluetooth.
  
#### FW Main Goals: ###
1. Plant Soil Monitoring and Watering System:
   The FW should check the soil moisture level, for this purpose "Watering Unit with Mositure Sensor and Pump" connected to C6. The Moisture level will be registered/saved each hour to a circular buffer. The amount of records will be decided in the future based on the free space left for logging purposes and the storage immunity to wear and tear. The FW should be able to send the logged data to the Host upon request via bluetooth (the protocol should be decided during the development).
   The moisture level will be reflected by C6 with its RGB LED by interpolation from green color; 100% humidity, to red color; critical or below critical humidity level. Critical humidity level will be parameter which should be decided by the user via the Host PC program. As far as I know the sensor do not report humidity level, it report voltage. I should do some experiments, comparison and calibration of the sensed humidity level with another humidity sensor by comparing their measurements when both of them located in the same soil humidity the (the exact methodology should be decided during the development, although the level of precision is not very important for me).
   When the sampled humidity level is equal or below critical C6 should turn on the water pump for predetermined amount of time. If the time or critical humidity percentage is not set by the user (via the PC Host program) the pump should not work.
   If after the irrigation the humidity level still at/below critical level C6 should raise fault flag. Fault flag should be sent to the Host as soon as it raised or immediately on the host connection.
   Fault flag could be cleared by acknowledging it via the PC host or by pressing on the C6 button. During the fault C6 should blink the RGB with red color at 1Hz frequency.
   During the fault C6 should not attempt to turn on the watering pump.
   Watering event or fault flag should be registered as log event as well.
   In the end soil moisture sampling successful watering event or fault occurring in the same (after the same) event (moisture sampling). I"m suggests to add the status flag (No Irrigation needed (regular soil sampling), Irrigation success, Failure) to the soil sample that caused it. Let me know your opinion.   

2. IR AC control:
	The plant with C6 situated in front of AC Unit I want to be able to control fortunately C6 has IR transmitter. I want to use it's IRDA to send commands and control the AC unit.
	I want to be able to turn it On/Off change operation mode Cool/Heat Speed and the temperature (All the basic operations). I have the access to the Remote control and will provide the exact protocol/codding in the future. The commands should be received via Bluetooth.
	
#### Host Main Goals ####
The primary goal of the host is to allow the user to control the C6 as presented in the FW Main Goals. Provide the control panel for AC unit. Display the Soil Moisture level and the fault flag if raised. Allow the user to reset the fault flag or send manual irrigation begin command (for the determined amount of time) on its will (the additional click should stop the irrigation (water pump)). The host should provide the user interface to view the stored irrigation/event log. All the communication between the Host and the FW is through the bluetooth connection. The program should run in background and be minimised and be reachable from the system tray (displayed as an icon alongside the battery and network settings). The Host icon should display the Error flag if Raised or the humidity level.
#### Architecture ####
We should decide the frameworks in which both FW and Host will be written.
I want you to present me with the options and the pros and cons of each.
Regarding the Host. I enjoyed the expireence the Tauri 2 with Rust backed provided me in my previous project but i"m not sure if it is suitable here because of the integration of the windows system tray...

#### Folder structure: ####
OfficeCTRL - Main folder (the name could be changed (offer me alternative name options))),
Inside OfficeCTRL 3 other folders:
- System - the coordinator folder which keep the information/context about both of the FW and Host folders, it keeps the LLM information/relevant skills/memories which is common to both of the folders/projects.
- FW - The actual firmware for NanoC6
- Host - The Windows PC program that communicates with the NanoC6 via Bluetooth.


References:
[M5Stack NanoC6 Dev Kit](https://shop.m5stack.com/products/m5stack-nanoc6-dev-kit?srsltid=AY6E9608jqRzz6HB2zgzDEC07PdiEg58yMePfQiqdDvRvVVxhrKqumle)
[Watering Unit with Mositure Sensor and Pump](https://shop.m5stack.com/products/watering-unit-with-mositure-sensor-and-pump)

Use the Socratic method to refine my requirements and to understand better the project goals. 
Check my decisions and offer alternatives where you find suitable.