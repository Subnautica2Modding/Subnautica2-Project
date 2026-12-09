# Subnautica 2 Project

The unofficial modkit for creating Subnautica 2 mods!

![alt text](Docs/Images/Header.png)

## FAQ

### What is the purpose of this project?

This project makes it as easy to make Subnautica 2 content as it is for the developers themselves! Add in your own logic, modify other game content at runtime, add new fuana, flora, map biomes, explorable areas, items, recipes, biomods, scannables, buildings, databank entries, story goals, resources, tools, audio, animations, vehicles... you get the gist. 

### Can I play the game in the project?

No. This project contains no source code from Subnautica 2 - not in C++, nor in blueprint code. All code that exists in the project are "stubs" - dummy code that defines the signature of game code, only used for references when making content. These references then point to the actual game code when the mod is loaded.

### Does this project contain Subnautica 2 source assets?

No. This project only contains assets from within the Subnautica 2's install directory. You also need to own the game and have it installed.

### Wait, but then how can I see the game's assets in the editor?

More on this later, but in a nutshell, the editor is directly loading and showing the contents in Subnautica 2's game install files, including its shaders!

## Setup

<details>
<summary><span style="font-size: 1.5em">Prerequisites</span><hr></summary>

You need to own Subnautica 2 and have the game installed.

The disk space that will be used - including custom engine and any intermediate folders created while using the project - is **60GB**. 

If you haven't done so already, [follow these instructions on linking your Epic Games and GitHub accounts](https://www.epicgames.com/help/en-US/c-Category_EpicAccount/c-ConnectedAccounts/how-do-i-link-my-unreal-engine-account-with-my-github-account-a000084938?sessionInvalidated=true). If you don't do this, the below custom engine link will return a 404 not found.

## Windows users

You need to install a [custom build of Unreal Engine 5.7](https://github.com/Buckminsterfullerene02/UnrealEngine/releases) (don't worry, you don't need to build or compile anything!). This build is approximately 15GB smaller than the vanilla build from Epic Games Store and is **necessary** to enable:
- Adding custom materials into the game
- Adding custom items, buildables, crafting recipes etc. into the game
- Working with and being able to open, reference, and use all game content in the project

It is best to install the engine:
- Closer to the root of the drive (if file paths get too long, things break)
- On a file path containing no spaces (some issues occur from not quoting paths correctly)
- Onto an SSD or NVMe
- On the same drive as you intend to put the project

You also need MSVC `v14.44.35207` or later, which you can install from Visual Studio 2022 or 2026 components installer. 

![MSVC](Docs/Images/MSVC.png)

## Linux users

While I haven't tested it, this project should also work on Linux - you can package mods for Win64 and Linux platforms from here, and the mods will work exactly the same way.

To keep the custom engine build size minimal, it is only built for Win64 platform. Therefore, on Linux, you will need to build the engine from source.

Build the engine version for the latest tag that this project is against - for example, if this project's last tag is `sn2-v0.1.1.0`, build on the engine commit on the same tag `sn2-v0.1.1.0`. 
https://github.com/Buckminsterfullerene02/UnrealEngine/tags

The instructions for building the engine and project is the same as any other Unreal Engine project on Linux - plenty of tutorials out there.

Note: I haven't tested any of the automation (Suzie, SN2 Mod Tools, Alpakit) on Linux. Results may vary, or require fixups. Please contribute with fixes if required!

</details>

<details>
<summary><span style="font-size: 1.5em">Setting up and opening the project</span><hr></summary>

## First time install

1. [Clone](https://docs.github.com/en/desktop/contributing-and-collaborating-using-github-desktop/adding-and-cloning-repositories/cloning-and-forking-repositories-from-github-desktop) or fork this repository. You may choose to download as `.zip`, but it will be much harder to get updates to the project if you do not clone it using `git` directly.

2. Open `GameInstallDirectory.txt` and paste in the location of your game install files like the example path. This should be the folder containing the `Subnautica2.exe` file.

3. Download FMOD for Unreal 2.03.13 from https://www.fmod.com/download (you have to sign up first). The plugin cannot be distributed in the project as the FMOD `.dll` files are copyrighted and require an FMOD account to aquire.

![FMOD-Download](Docs/Images/FMOD-Download.png)

4. Run this command in powershell from the project folder to extract FMOD DLLs. Change the path to match the location where you downloaded the file to. **Do not** drop the plugin files from the zip into the project.
```ps1
powershell -ExecutionPolicy Bypass -File setup-fmod.ps1 -FMODPluginZip "C:\Users\yourusername\Downloads\fmodstudio20313ue5.7win64.zip"
``` 

5. Run this command in powershell from the project folder to copy the FMOD banks to the project. **Rerun this command anytime the game gets an update.**
```ps1
.\copy-fmod-banks.ps1
```

6. Now right click on `Subnautica2.uproject`, select **Switch Unreal Engine version**, then select to the folder containing the `Engine` folder from the custom engine.

![Switch engine ver](Docs/Images/Switch-Version.png)

For example mine is here (obviously pick the path where you installed the engine to):

![Select engine ver](Docs/Images/Select-Version.png)

7. Open `Subnautica2.uproject`. It may spend some time compiling some plugins first (2-10 mins depending on your hardware).

## Upgrading from a previous engine and project version

1. Do a `git pull` of the repository so you get all the latest changes
2. Download the new custom engine version (if there is one) and replace the old one with it (by deleting the old one first, then unzipping the new one)
3. Check if the fmodstudio plugin version has updated. If it has, go through steps 3 and 4 in the above section once more but with the new fmodstudio plugin
4. Re-run `copy-fmod-banks.ps1` to get the updated fmod banks
5. Go through step 6 above to switch your `Subnautica.uproject` file to the new engine install

</details>

<details>
<summary><span style="font-size: 1.5em">Getting game content into the project</span><hr></summary>

The custom engine is configured to mount the cooked game content directly from your game install files.

All you need to do, is open `GameInstallDirectory.txt` and paste in the location of your game install files like the example path. 

Now when you open the editor, the game content should all be visible!

> [!NOTE]
> Content in the editor is read-only, meaning that even if it allows you to edit the asset, the package cannot be saved and the value will be lost the next time you open the editor. Later on, I will show you how to create uncooked copies of some assets which you can use in your mods.

</details>

## Guides

<details>
<summary><span style="font-size: 1.5em">Navigating the project</span><hr></summary>

Once the project is open and you can see all the content, there are some additional tips you need to know to use it properly (aside from common UE editor actions):
- When opening levels, you can search for `BP_Ocean` in the details panel and click the eye icon to hide it, so everything is not blurry
- To simulate the day/night cycle in the level without entering PIE (Play In Editor), click the `Time Of Day` button above the viewport and click `Open Root Sequence`. Then click play to start the cycle sequence. You can use the scrubber to instantly get to the time of day you want
- When opening blueprints and widgets, you will just see a properties view. To see more info about the asset:
    - Right click on blueprints and click "Make Uncooked Bluepriny Copy", this then allows you to see the component tree, variables, functions and events
    - Right click on widgets and click "Make Uncooked Widget Copy", this makes a copy of the cooked widget into an uncooked one with the full widget tree and animations
    - Right click on animation blueprints and click "Make Uncooked Animation Blueprint Copy", this does the same as blueprints and widgets
    - Right click on animation sequence and click "Make Uncooked Animation Copy" to make editable copy of an animation
    - Right click on skeletal mesh and click "Make Uncooked Skeletal Mesh Copy" to make editable copy of a skeletal mesh
    - Right click on FMOD events and click "Play" or "Stop" to play or stop the audio
- You can directly ctrl+c ctrl+v cooked data assets (and other simple asset types) into your mods. This is especially useful for making new items (see the section below on adding custom items for more info) by copying off of game data assets.
- If you open `L_Main`, open the World Partition viewer and select a small (emphasis on small) box to load in the region of objects there. SMALL! SMALL! If you select a large area, it will consume an extreme amount of RAM and take a long time to load!
- To enable/disable certain dev blockouts or "layers" of the main world, go to `Window` > `Data Layers`, then check/check layers as you see fit.

</details>

<details>
<summary><span style="font-size: 1.5em">Making mods</span><hr></summary>

## Making your first plugin mod

The term "plugin mod" refers to a mod which is installed into the `<game install dir>\Subnautica2\Mods` directory as a content-only plugin, where the engine natively loads the assets and configs from that location. 

The following features are available from plugin mods, over storing mods in the `Content/Mods/` folder:
- You can add new entries to any `.ini` files that the game uses, and the engine will merge those into the game's ones automatically. So if you mod involves defining new `.ini` changes, you don't need to ask users to add them in manually, which reduces room for human error. It also means that when the mod is uninstalled, configs are not left behind in the game's install files
- You can define more metadata about your mod and the engine will handle that natively, such as dependencies. For example, if you set your mod to depend on a plugin called "SN2ModLib" and the user doesn't have that installed, the game will refuse to load because it is missing a required dependency to load your plugin
- Supports more users out of the box, in that Alpakit will also package the mod for WinGDK (alongside Windows), which is all Xbox gamepass users. The engine will choose the platform to load. If you compile the engine from source, you can also package for more platforms, though there currently isn't any point as the game itself only supports Windows and gamepass
- The lack of requiring a mod loader like UE4SS also makes support for Linux users through a compatibility layer like Wine/Proton just work, because the engine will load your mod from the Windows folder.
- The plugin's asset registry (which is basically a manifest of files in the mod) is merged with the game's at startup, which allows for the below section to be possible `Creating new items, recipes, biomods, scannables, buildings, databank entries or story goals`
- Blueprint mod loading, if using SN2ModLib plugin as a dependency for loading your blueprint `ModActor`

### Creating the plugin

First, navigate to the Plugins menu:

![alt text](Docs/Images/Plugin-Mod-1.png)

Now click "Add plugin":

![alt text](Docs/Images/Plugin-Mod-2.png)

Click "Content-only plugin" and enter your mod name, author, description etc. details. **Do not change the project path!**

![alt text](Docs/Images/Plugin-Mod-3.png)

Then, right click the plugin in the content browser and click "Add to favorites" so you can see it in the side more easily:

![alt text](Docs/Images/Plugin-Favorite.png)

Now right click the plugin and go to Plugin > Edit:

![alt text](Docs/Images/Edit-Plugin.png)

In the window that appears, set the "Friendly Name" of your plugin, which is the name that is shown to users. Typically you set this to your plugin name but with spaces in, e.g. "MyPlugin" -> "My Plugin". You can also set dependencies, version, is beta etc. None of those URL fields are used in-game but you can set them anyway if you wish to.

### Using SN2ModLib to load your blueprint

If SN2ModLib is loaded, it will scan all plugin mods for a blueprint actor called `ModActor` in their roots. 

So in your plugin's root folder, create a new blueprint of type Actor and call it it `ModActor`.

Inside `ModActor`, click on `Class Settings` along the top:

![alt text](Docs/Images/SN2ModLib-1.png)

Then, in the interfaces section, click `Add` and search for `BPI_SN2Mod_V1`:

![alt text](Docs/Images/SN2ModLib-2.png)

Double clicking on the interfaces `ModPreBeginPlay` and `ModBeginPlay` will spawn them into the graph:

![alt text](Docs/Images/SN2ModLib-3.png)

Use `ModPreBeginPlay` for:
- Registering keybinds
- Pre-init mod setup
- Editing blueprint object templates

Use `ModBeginPlay` for anything other normal blueprint logic.

> [!IMPORTANT]
> Do not use the normal `BeginPlay` event for mod logic, because it does not garuantee that all the other mods have finished initialising yet, and this may break your mod's functionality depending on what you're doing.

And that's it! Now follow the part below about packaging your plugin (super quick n easy!) and make sure you follow the part where it says you need to depend on the SN2ModLib plugin.

### Packaging your plugin

First, click on the Alpakit button in the toolbar:

![alt text](Docs/Images/Plugin-Mod-Packaging-1.png)

It will open a window with a list of plugins:

![alt text](Docs/Images/Plugin-Mod-Packaging-2.png)

I always have this window docked to the side so it can be clicked on quickly:

![alt text](Docs/Images/Plugin-Mod-Packaging-3.png)

If your mod depends on SN2ModLib, you must check "Uses SN2ModLib" which just does the same as adding it into your dependencies list in the Plugin > Edit menu from before.

Then simply find your mod plugin and click "Cook & Install". If you want to do multiple at once, use the checkboxes to select multiple and then click "Cook & Install" at the top.

Your mod will be installed to the `<game install dir>/Subnautica 2/Mods/` directory.

## Creating new items, recipes, biomods, scannables, buildings, databank entries or story goals

Subnautica 2 uses data assets to define various gameplay content which are scanned in when the game is loaded - there is NO hardcoding and NO hacky workarounds required to "hook" into this system! The following content can be added into the game using only this project:
- Items (tools, intermediates, food, upgrades etc - stuff that goes in your inventory)
- Crafting recipes
- Crafting recipe categories
- Biomods
- Scannables (objects that you scan in the world to unlock anything that depends on them)
- Buildings (that show up in your build menu)
- Building categories
- Databank entries
- Story goals
- And more..

Most of the game's existing data assets (DAs) are stored in `Content/Data` and here are some folder names of things that you can also add in yourself:

![alt text](Docs/Images/Game-DA-List.png)

### Example: Creating a drinkable acid bottle (made of acid)

So let's say I want to add a new water bottle, but its made from acid and drinking it damages you. Because why not?

Generally, it's easiest to find a game data asset to "base" you modded one from, so here I would go to `Content/Data/ItemType` and search "water" and see that the water bottle is at `DA_Water_ItemType`.

Now, select and ctrl+c the DA to copy it. Then go to your plugin and paste it in an appropriate folder (or root if you're unorganised). Rename it to something like `DA_<yourmodname>_<whatitis>_<typeofDA>` e.g. `DA_ExampleMod_AcidBottle_ItemType`. 

Open the data asset and see "Base Asset" at the top. Click the dropdown and search for the one you copied it from. This "links" your modded data asset with a base game one, which is useful because if/when the devs change the structure of a data asset during development (which happens a lot during early access), you can choose fields you want to keep overriden with your modded changes, and then the rest to sync with the linked base game asset. For some asset types (like base peices), this WILL save a lot of time (it's saved me hours).

![alt text](Docs/Images/DA-Link-Open.png)

Now, there are some fields in a DA that you can ignore, while others you want to change. It heavily depends on the asset type and what you want to do. In this example, I want to change:
- Actor class - my own acid bottle model and logic (if required)
- Item description - description of acid bottle
- Tunable data - what "drinking" the acid bottle does

I want to model my acid bottle from the water bottle one, so first I click this to jump to the water bottle blueprint:

![alt text](Docs/Images/Acid-Bottle-0.png)

Right click and select "Make Uncooked Blueprint Copy" and select your plugin mod

![alt text](Docs/Images/Acid-Bottle-1.png)

![alt text](Docs/Images/Acid-Bottle-2.png)

I edited the material slot to use some random yellow game material to make it look different:

![alt text](Docs/Images/Acid-Bottle-3.png)

**Now here's the important part**. Click on the `Asset Data Component` and scroll down in the details panel until you see `Asset User Data`:

![alt text](Docs/Images/Acid-Bottle-4.png)

Asset user data provides functionality for adding metadata to objects. This kind of metadata can provide additional contextual information about the objects to various game systems. 

You can see here, one of the assets added is the `DA_Water_ItemType` that I copied my modded one from. I need to set this to my modded one now, so that the game picks this up. Otherwise, you will not be able to pickup your actor item if its dropped in the world. Or other bugs related to other data asset types.

![alt text](Docs/Images/Acid-Bottle-5.png)

Now I set the description to something (best to make a string table in your mod and assign it to that, so someone can make translations of it more easily).

And then the tunable data:

![alt text](Docs/Images/Tunable-Data-1.png)

![alt text](Docs/Images/Tunable-Data-2.png)

This will make me lose 10 thirst and 20 health for drinking it.

Now, on the right side, click the blue refresh icons to change them to padlocks, meaning that syncing the data asset to the base game one (if it changes) will not override your changed fields:

![alt text](Docs/Images/Acid-Bottle-6.png)

Now we need to actually make the recipe for the acid bottle. Recipes are typically stored in `Content/Data/CreaftingRecipes` and the subfolder based on where you craft it like `Fabricator`. So I will copy `Content/Data/CraftingRecipes/Fabricator/DA_WaterRecipe` to my plugin mod and call it `DA_ExampleMod_AcidBottle_Recipe`.

Now I just change the values I need, like the output to my ItemType and the requirements (crafting recipe) to make it made of 1 strong acid and 1 mild acid. Oooh tasty! Then make the changed fields locked and I am done!

![alt text](Docs/Images/AcidBottleRecipe.png)

And that's it! Package with alpakit, and when you launch the game, your data is automatically scanned and registered into the game. Here is my acid bottle in the game:

![alt text](Docs/Images/Acid-Ingame1.png)

![alt text](Docs/Images/Acid-Ingame2.png)

And yeah, its basically all the same process for whatever else you are adding in your mod...

<details>
<summary><span style="font-size: 1em">Demo screenshots</span><hr></summary>

![alt text](Docs/Images/Plugin-Mod-Demo-0.png)

![alt text](Docs/Images/Plugin-Mod-Demo-1.png)

![alt text](Docs/Images/Plugin-Mod-Demo-2.png)

![alt text](Docs/Images/Plugin-Mod-Demo-3.png)

![alt text](Docs/Images/Plugin-Mod-Demo-4.png)

</details>

If you have 1 hour 20 mins to spare (just kidding, watch it on the side), I released a commentry video of me showing you how to make a plugin mod with SN2ModLib and other random modkit tips and tricks.

[![Watch the video](https://img.youtube.com/vi/7F4wbRgKQr0/0.jpg)](www.youtube.com/watch?v=7F4wbRgKQr0)

I also released a commentary video of me adding a new RGB disco light. It's 1 hour long and in the middle I'm mostly trying to figure out why it's not working - but the first 20 mins and last 20 mins are the most useful parts!

[![Watch the video](https://img.youtube.com/vi/50UhTEQ8NwU/0.jpg)](https://www.youtube.com/watch?v=50UhTEQ8NwU)

</details>

<details>
<summary><span style="font-size: 1.5em">Guides archive</span><hr></summary>

> [!WARNING]
> This section contains archived guides using methods no longer recommended.

### Making your first blueprint mod

A blueprint mod is used to add in your own logic, modifying other game contents at runtime, adding new fish, fuana, maps, etc. From this "entry point", the mod needs to be loaded in using an external/third-party mod loader, such as UE4SS or a standalone BP mod loader.

Follow the guide on setting up a simple blueprint mod with UE4SS: https://docs.ue4ss.com/dev/feature-overview/blueprint-modloader.html

So, you should have a blueprint actor called `ModActor` in `Content/Mods/<yourmodname>/`.

This project contains `DemoMod` to start with which you can use to follow along with this guide and check that everything is setup correctly. You should see this when you enter the in-game main menu after packaging:

![Demo mod in-game](Docs/Images/DemoMod-ingame.png)

### Packaging the mod (manual)

In this project, we use pak chunks to package your mod files into `.pak` + `.ucas` + `.utoc` mods.

In your mod folder, right click and select **Miscellaneous > Data Asset**:

![Paking-Step-0](Docs/Images/Paking-Step-0.png)

Now search for and select `Primary Asset Label`.

![Paking-Step-1](Docs/Images/Paking-Step-1.png)

To follow standard UE naming conventions, call it `PAL_yourmodname` e.g. `PAL_DemoMod`.

![Paking-Step-2](Docs/Images/Paking-Step-2.png)

Open the asset, set `Cook Rule` to `Always Cook`, and check `Label Assets in My Directory`, like so.

![Paking-Step-3](Docs/Images/Paking-Step-3.png)

Enter a number between `1` and `300` in this chunk Id field and press Ok. **Do not enter 0 for the Id!**

> [!IMPORTANT]
> Each mod **must** use a seperate pak chunk number to get packaged seperately from each other! Take note of each pak chunk Id you are assigning to files in each mod.

![Paking-Step-4](Docs/Images/Paking-Step-4.png)

This PAL is a good pal, because it will automatically assign all files in your mod folder with the chunk Id you set for it. It does not get packaged into the game (unless you explicitly tell it to), as it's just a tool for the editor.

Now do `Ctrl` + `S` to save.

Simply click on to `Platforms` -> `Windows` -> `Package Project`:

![Paking-Step-5](Docs/Images/Paking-Step-5.png)

Now select the output folder location. It doesn't matter much where you put it, so I always just put it into the template project folder. It will create a `Windows` folder. You don't need to delete this folder between packages.

The first time you package it might take a while, as it will likely need to compile some shaders.

Once it is done, you will hear a noise and it will say Packaging complete.

Now navigate to the `Windows/Subnautica2/Content/Paks` folder, you should see all pakchunk files here. There will always be a `pakchunk0` which contains all other packaged editor assets, and it is quite large, so this is why you mustn't set your chunkId to 0.

![Paking-Step-7](Docs/Images/Paking-Step-6.png)

### Installing the packaged mod (manual)

First copy the pakchunk id files, for the number you entered for your mod files. E.g. you set your id to 14, so copy `pakchunk14-Windows.pak`, `pakchunk14-Windows.utoc` & `pakchunk14-Windows.ucas`. 

Navigate to `<steam install>\Subnautica2\Subnautica2\Content\Paks\LogicMods\` and create a folder for your mod (if `LogicMods` folder is not there yet, make it). It should have the same name as the mod folder in the unreal engine project.

Now paste your pakchunk files into the mod folder.

Rename the pakchunk files to the same name as the mod folder in the project, keeping their extensions.

**Important:** The files must be the same name as the mod folder in the unreal engine project! If you change the mod folder name in the project later, make sure the update the file names to match it! E.g. if the mod folder in the project is `MyMod`, the files must be called `MyMod.pak`, `MyMod.ucas`, `MyMod.utoc`.

### Automation: SN2 Mod Tools

The above steps are too manual to repeat over and over, but I explained them first so that you understand what the automation is actually doing (in case something breaks and you need to look at why).

So this is where the SN2 Mod Tools plugin, primary developed by `bmartin127`, comes in to help reduce the load.

In the editor, in the play in editor toolbar, you will notice the button for Mod Tools:

![alt text](Docs/Images/Mod-Tools-Menu.png)

First open `Plugin settings...` and check that the game directory install path is correct, or change it if it isn't.

If you want to make a new mod with the `ModActor` and `PAL` settings, click `New mod...` and type in mod name, and it will create the mod folder, the assets, and assign an unused chunkid to it.

Then to cook the project and install a mod, right click on the mod folder and select `Cook & Install`. 

![alt text](Docs/Images/Right-click-menu.png)

If you have multiple mods that you want to install after a single cook, you may also click on `Install` and that will install that mod's packaged files without having to recook again. And to uninstall the mod, just `Uninstall` button.

Finally, you can quickly launch SN2 by clicking the Mod Tools button and clicking `Launch Subnautica 2`. **Note:** it only works when the game is installed through steam.

</details>

## More info

<details>
<summary><span style="font-size: 1.5em">Resources to help you make mods</span><hr></summary>

Brilliant guides are in here for all sorts of modding methods - most useful in context of this project are those in the "Intermediate Modding" section and higher.

https://github.com/Dmgvol/UE_Modding/

Also start with a basic mod idea, such as changing a property on a blueprint.

## UE4SS

### Installation

If you don't have UE4SS installed already:
1. Grab the `zDEV-UE4SS_v3.0.1-xxxx-xxxxxxxx.zip ` file from [the bottom of the experimental-latest release](https://github.com/UE4SS-RE/RE-UE4SS/releases/) under "Assets"
2. Navigate to your game directory:
`\steamapps\common\Subnautica2\Subnautica2\Binaries\Win64\`
3. Extract all files from the zip directly into the Win64 folder
4. Launch game

### Uninstallation/disable 

If you want to uninstall or disable UE4SS:
1. Navigate to game directory
`\steamapps\common\Subnautica2\Subnautica2\Binaries\Win64\`
2. Delete or rename file `dwmapi.dll`

### Usage

Here are some docs to help you get started with UE4SS:
- [UE4SS Docs](https://docs.ue4ss.com/dev/)
- [UE4SS Live Viewer](https://docs.ue4ss.com/dev/feature-overview/live-view.html)

One thing that is very useful with UE4SS is its ability to dump information about the game's classes. You can do a C++ header dump which provides lots of juicy info about the game which you can access from the template.

## FModel

Download FModel from here: https://fmodel.app/

FModel is a fundamental tool for researching how to make a mod and how the game works. You typically need it open alongside Unreal Engine to cross reference and search for stuff.

Please follow these docs to get started with FModel:
- [Setting up FModel](https://github.com/Dmgvol/UE_Modding/blob/main/TheBasics/ExportingFModel.md)
- [Using FModel](https://github.com/Dmgvol/UE_Modding/blob/main/TheBasics/UsingFModel.md)

Please note that you can either [dump your own](https://github.com/Dmgvol/UE_Modding/blob/main/TheBasics/Extractingusmap.md#step-3-extract-usmap-file) `.usmap` file using UE4SS, or you can get the `.usmap` file from the `Automation` folder in this project repository.

</details>

<details>
<summary><span style="font-size: 1.5em">How the "cooked editor" project works</span><hr></summary>

I have known about "cooked editor" for a couple of years, but I never really had a game to sit down with and put the research into it. Now, with Subnautica 2, I finally had a reason to! This modkit is the first of its kind - it is the first Unreal Engine project that directly uses the cooked assets from the game install and successfully loads in all assets and shaders! Cooked editor modkits have been created before, but never to the level of loading in compiled shaders, being able to open cooked levels, enable world partition streaming and more.

I have written a guide containing all of the technical information required for this to be replicated for other games - and that it has! Due to this work, the Palworld modkit is reaching this level of completeness, which serves an even greater audience of modders for years to come!

https://buckminsterfullerene02.github.io/dev-guide/ModSupport/ModKits/DeveloperModkits/CookedEngine.html

</details>

## Credits to:

- wondy for reversing and implementing the game's engine shader changes, allowing for custom materials to work without crashing the game
- axolotl/bmartin for developing the initial version of SN2 Mod Tools plugin and setting up the FMODStudio plugin
- paboyafx for figuring out the final fix required to get custom items working
- pierrekin for engine patches for native Linux support for this project and cross compiling shaders to windows
- personareason for reporting issues with the modkit project 
- Archengius & truman for making the goated jmap and Suzie tools
- Archengius, truman, Narknon, LongerWarrior & Ryn for advice & insight on some issues
- Narknon for providing a starting set of engine patches from his work on the DBSZ cooked editor modkit

*This project is not endorsed by, directly affiliated with, maintained, authorized, or sponsored by Unknown Worlds Entertainment or KRAFTON. All product and company names are the registered trademarks of their original owners. The use of any trade name or trademark is for identification and reference purposes only and does not imply any association with the trademark holder of their product brand.*

*No information, resources or advice has been provided by Unknown Worlds Entertainment or KRAFTON in the making of this project.*

### Please return the favour!

Speaking of credits... if you release a mod using this project, I only ask that you add a credit to the project in your mod description - something like

> Created using the Unofficial Subnautica 2 modkit https://github.com/Subnautica2Modding/Subnautica2-Project/

## Thanks and happy modding!

\- Buckminsterfullerene