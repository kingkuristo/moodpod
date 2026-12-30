# MoodPod

A small glass island for Windows that finds a song for your mood.

![MoodPod with a song it found, and its opening view](docs/preview.png)

It rests as a small pill and opens when you point at it:

<img src="docs/pill.png" alt="MoodPod as a pill" width="188">

- **Works straight away.** One small file. No account, no key and nothing else to install.
- **Your own words.** Choose a mood or type one, in English or Malay.
- **Play it anywhere.** Open the song in Spotify, YouTube or Apple Music with one click.
- **Real songs, real covers.** Each song the AI suggests is looked up in an open music encyclopedia before you see it.
- **Learns your taste.** It avoids repeats and songs you turned down, and keeps the ones you love.
- **Optional AI.** It runs on your own PC, free, and sets itself up in one click.
- **Yours to style.** Clear or frosted glass, five colours, three sizes, any position.
- **Private.** Your moods stay on your PC, and there is no analytics.

**Contents:** [Install](#1-install) · [Get a song](#2-get-a-song) · [Add AI](#3-add-ai-optional) · [Everyday use](#everyday-use) · [Change the look](#change-the-look) · [Fix a problem](#fix-a-problem) · [Your data](#your-data) · [Build it](#build-it-yourself)

## Before you start

You need a PC with 64-bit Windows 10 (version 1703 or later) or Windows 11. An internet connection gives you album covers, and lets you open songs.

For the optional AI, you also need Windows 10 version 22H2 or later, 9 GB of free space and, ideally, 8 GB of memory or more.

## 1. Install

1. Download **MoodPod.exe** from the [latest release](../../releases/latest).
2. Move it to a folder where it can stay, such as `Documents`. Then double-click it.
3. If Windows says it protected your PC, choose **More info > Run anyway**. This appears because the app is not signed. You can compare the file with the SHA-256 on the release page first.

The island opens at the top left of your screen, then rests as a pill.

## 2. Get a song

1. Point at the pill, or press **Ctrl+Alt+M**.
2. Choose **Chill**, **Hype**, **Down** or **Cozy**. Or type how you feel, such as *tired after work* or *hujan dan kopi*, and press **Enter**.
3. Choose **Spotify**, **YouTube** or **Apple Music** to play the song.

Not quite right? **Another** finds a different song for the same mood.

These are **quick picks**: about 100 well-known songs, sorted by mood. You can stop here. The next part is only for AI.

## 3. Add AI (optional)

| | Quick picks | AI |
|---|---|---|
| Setup | None | One click, about 4 GB to download |
| Understands | Common mood words | Any mood in your own words |
| Songs | About 100 well-known ones | Whatever the AI knows |
| Memory | Very little | About 2 to 3 GB while it finds a song |

<img src="docs/ai-setup.png" alt="The AI setup view" width="394">

1. On the island, choose **Set up**. If you don't see it, choose **⋯ > Set up AI…**.
2. Choose **Set up AI**. MoodPod installs [Ollama](https://ollama.com), a free app that runs AI on your PC, and downloads a model that suits your PC's memory.
3. Wait for **AI is ready**. This can take a while on a slow connection, and you can keep using MoodPod meanwhile.

The first song after a break takes longer, while the AI loads.

**Already use Ollama?** MoodPod finds it by itself. It uses `llama3.2` unless you choose another model under **⋯ > AI model**.

**If the AI can't answer,** you get a quick pick instead, with a note saying why. Songs the AI makes up are caught, because each one is looked up first.

## Everyday use

| To do this | Do this |
|---|---|
| Open the island | Point at it. It closes when you move away |
| Open it ready to type | Press **Ctrl+Alt+M** |
| Read about the album | Click its cover. It opens on MusicBrainz |
| Keep a song | **Love it** |
| Never get a song again | **Not it** |
| Move the island | Drag it. It settles near edges and the middle |
| Hide or show the island | Click its icon by the clock |
| Start with Windows, or quit | Choose **⋯** at the top |
| Find a tune by humming | **⋯ > Find a song by humming** opens AHA Music, a separate website |

### Songs you love

Choose the heart at the top. Click a song to open it again, or its heart to remove it.

<img src="docs/loved.png" alt="The list of songs you love" width="394">

## Change the look

Choose the sliders button at the top.

<img src="docs/customise.png" alt="The Customise view" width="394">

| Setting | What it does |
|---|---|
| **Shape** | Rest as a pill, or stay open |
| **Glass** | **Clear** shows what is behind it. **Frosted** blurs it, and needs Windows 10 version 2004 or later |
| **Screenshots** | Appears with **Frosted**. **Show** lets the island appear in screenshots, and updates the blur once a second. **Hide** keeps it out of them, and the blur is smoother |
| **Songs from** | AI when it is ready, or always quick picks |
| **Free RAM** | How soon the AI leaves memory after a song. Sooner frees memory, but the next song takes longer |

## Fix a problem

| Problem | What to do |
|---|---|
| A drawn picture instead of the album cover | Check your internet connection, and that **⋯ > Check songs and show covers online** is ticked. Some albums have no cover in the archive |
| "Ollama isn't running" | Choose **Start it** |
| "The AI model isn't downloaded yet" | Choose **Set up**. If you use other models, pick one under **⋯ > AI model** |
| "Ollama had a problem", with a line about memory | Close other apps, or choose a smaller model such as `llama3.2:1b` under **⋯ > AI model**. To get it, run `ollama pull llama3.2:1b` |
| AI setup stopped | Choose **Try again**. The AI model carries on from where it stopped |
| Spotify opens in the browser | Install the Spotify app, and it opens there instead |
| **Ctrl+Alt+M** does nothing | Another app uses it. Point at the island instead |
| The frosted glass flickers | Set **Screenshots** to **Hide** |
| The island is missing | Click its icon by the clock. If there is no icon, start `MoodPod.exe` again |

## Update or remove

- **Update:** choose **⋯ > Quit**, replace `MoodPod.exe` with the new one and open it. Your settings and songs are kept.
- **Remove:** untick **⋯ > Start with Windows**, choose **Quit**, then delete `MoodPod.exe` and the folder `%APPDATA%\MoodPodIsland`. If you added AI and don't use Ollama for anything else, uninstall **Ollama** in Windows Settings and delete the folder `%USERPROFILE%\.ollama` to remove its models.

## Your data

- **Moods** are never sent anywhere. The AI runs on your PC.
- **Song titles and artists** go to [MusicBrainz](https://musicbrainz.org), to check that a song exists, and the album's cover comes from the [Cover Art Archive](https://coverartarchive.org). To turn this off, untick **⋯ > Check songs and show covers online**.
- **Settings, loved songs and recent songs** are in `%APPDATA%\MoodPodIsland`.
- **Your microphone** is never used.

If someone types that they may hurt themselves, MoodPod shows where to find support instead of a song. That stays on the PC too.

## Build it yourself

On Linux, or Windows with WSL:

```sh
sudo apt install cmake g++-mingw-w64-x86-64
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=mingw.cmake
cmake --build build
```

| File | Purpose |
|---|---|
| `src/main.cpp` | The island: drawing, animation, mouse and keyboard |
| `src/ai.cpp` | Finds a song with Ollama, or falls back to a quick pick |
| `src/picks.cpp` | The quick picks and their mood words |
| `src/music.cpp` | Looks songs up in MusicBrainz and gets their covers |
| `src/setup.cpp` | One-click AI setup |
| `src/settings.cpp`, `src/net.cpp`, `src/json.h` | Saved settings, web requests and JSON |
| `src/hum.cpp`, `src/keys.cpp` | Experimental: humming inside the app, with your own ACRCloud key. Left out unless you add `-DHUMMING=ON` |

To try it without Ollama or the internet, build with `-DTESTING=ON` and run `tests/fake_world.py`, which pretends to be both. The notes at the top of that file say how.

To add a quick pick, add its artist and title to a mood in `src/picks.cpp`.

## Credits

Song details come from [MusicBrainz](https://musicbrainz.org), an open music encyclopedia. Covers come from the [Cover Art Archive](https://coverartarchive.org), a project of MusicBrainz and the Internet Archive. Thank you to everyone who contributes to them.

Covers belong to their artists and labels. MoodPod shows a small one to identify the song, keeps no copies and is free. If you own a cover and don't want it shown, please open an issue. The covers in the pictures above are placeholders.

MoodPod is an independent project. It is not made or endorsed by MusicBrainz, the Internet Archive, Ollama, Spotify, YouTube, Apple or AHA Music.

[MIT License](LICENSE)
