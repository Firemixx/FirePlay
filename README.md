# FirePlay
# Hello! There is based on ESP32 console/launcher of games
## And there is steps to repeat it yourself and architecture


# How to repeat it?
1. Take checklist:
   - 1 ESP32
   - 4 Resistors 10K Om
   - 1 Joystick with X,Y,button pins
   - 2 OLED 128x64 I2С displays
   - Some wires
2. Buy it all or take from storage
3. Connect pins like this:
   - SLC Info screen pin = 22 pin of ESP32
   - SDA Info screen pin = 21
   - SLC Play screen pin = 19
   - SDA Play screen pin = 18
   - Joystick X pin = 34 pin of ESP32
   - Joystick Y pin = 35
   - Connect buttons to ESP32 by pulldown connection tipe like this:
       Use item button - 33 pin of ESP32
       Interact button - 32
       Inventory previus button - 26
       Inventory next button - 27
4. Check all yourself after connect power🙏
5. Install this code into controller


# How it work?
All games - in folder ```/src/games```. All starting ```main.cpp``` that taking role of the "bridge" between hardware and game by ```HardwareContext``` in ```Game.h``` . All games have API or "tales" to hardware from class ```IGame```

About game FireRogueLike, I tried to make it by Entity Component System(ECS). All built from parts. It`s all.





SOOOOOOOOOOOOOOOOOO..... Thats all! Thanks for reading and using my code!
