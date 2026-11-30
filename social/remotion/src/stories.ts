import type {PostProps} from "./Post";

export type Story = PostProps & {
  /** Composition prefix, e.g. S1 -> S1Wide / S1Square. */
  id: string;
  /** Short name for the copy deck. */
  name: string;
};

/**
 * Six X posts. Each stands alone, states one claim, and proves it with a real
 * capture. Numbers come from the repo's benchmark and coverage runs.
 */
export const stories: Story[] = [
  {
    id: "S1",
    name: "No emulator",
    kicker: "escape from butcher bay // 2004",
    accent: "#7fd4ff",
    beats: [
      {
        src: "assets/courtyard-walk.mp4",
        video: true,
        caption: "A 2004 Xbox game, native on Apple Silicon.",
        seconds: 4.8,
      },
      {
        src: "assets/johns-4k.jpg",
        caption: "Recompiled, not emulated.",
        seconds: 6,
      },
      {
        title: "XBE → C → Metal",
        caption: "The shipped binary, translated.",
        seconds: 4,
      },
    ],
    endTitle: "Native Metal · 4K output",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S2",
    name: "39 levels, one key",
    kicker: "",
    accent: "#9ee7a8",
    beats: [
      {
        src: "assets/menu.jpg",
        caption: "F2: every level, four chapters.",
        seconds: 5,
      },
      {
        src: "assets/level-switch.mp4",
        video: true,
        caption: "Selecting a level from the menu.",
        seconds: 8,
      },
    ],
    endTitle: "39 levels · one key",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S3",
    name: "RT: a historical comparison",
    kicker: "hybrid rt // november 27 test",
    accent: "#ffc36b",
    beats: [
      {
        src: "assets/rt-composited.jpg",
        caption: "RT comparison at strength 1.0.",
        seconds: 5,
      },
      {
        src: "assets/rt-delta.jpg",
        caption: "Same-frame difference, amplified 8×.",
        seconds: 5,
      },
      {
        title: "GPU cost unverified",
        caption: "The earlier frame-time claim was withdrawn.",
        seconds: 4,
      },
    ],
    endTitle: "Current performance needs a retest",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S4",
    name: "A historical benchmark",
    kicker: "november 27 // historical benchmark",
    accent: "#b39dff",
    beats: [
      {
        src: "assets/bench-fps.png",
        fit: "contain",
        caption: "Frame rates from the November 27 run.",
        seconds: 5,
      },
      {
        title: "Frame time unverified",
        caption: "The old GPU total combined command averages.",
        seconds: 5,
      },
      {
        src: "assets/courtyard-4k.jpg",
        caption: "The current build needs a fresh test.",
        seconds: 4,
      },
    ],
    endTitle: "Current performance needs a retest",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S5",
    name: "The details survive",
    kicker: "fidelity // 4x msaa",
    accent: "#7fd4ff",
    beats: [
      {
        src: "assets/barbedwire-4k.jpg",
        caption: "Alpha-tested wire. 4× MSAA.",
        seconds: 6,
      },
      {
        src: "assets/johns-4k.jpg",
        caption: "Subtitles and HUD intact.",
        seconds: 6,
      },
      {
        title: "The original art",
        caption: "No texture packs.",
        seconds: 4,
      },
    ],
    endTitle: "MetalFX 4K + CAS",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S6",
    name: "Coverage needs a retest",
    kicker: "coverage // verification pending",
    accent: "#ff9f9f",
    beats: [
      {
        src: "assets/menu.jpg",
        fit: "contain",
        caption: "The selector lists 39 packages.",
        seconds: 6,
      },
      {
        title: "Map identity unverified",
        caption: "The earlier sweep needs to be repeated.",
        seconds: 4,
      },
      {
        title: "Built on xboxrecomp",
        caption: "Source and current status in the repo.",
        seconds: 4,
      },
    ],
    endTitle: "Coverage needs a retest",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
];
