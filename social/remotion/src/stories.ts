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
        src: "assets/courtyard-4k.jpg",
        caption: "A 2004 Xbox game, native on Apple Silicon.",
        seconds: 6,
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
    endTitle: "4K · Metal · 60 fps",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S2",
    name: "39 levels, one key",
    kicker: "level switcher // 39 packages",
    accent: "#9ee7a8",
    beats: [
      {
        src: "assets/menu.jpg",
        caption: "F2: every level, four chapters.",
        seconds: 5,
      },
      {
        src: "assets/menu-act4.jpg",
        caption: "Pick one. It loads in place.",
        seconds: 5,
      },
      {
        src: "assets/cryo.jpg",
        caption: "0.4 s. No restart.",
        seconds: 5,
      },
    ],
    endTitle: "39 levels · one key",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S3",
    name: "RT for 0.52 ms",
    kicker: "hybrid rt // metal",
    accent: "#ffc36b",
    beats: [
      {
        src: "assets/rt-composited.jpg",
        caption: "Ray-traced contact shadows.",
        seconds: 5,
      },
      {
        src: "assets/rt-delta.jpg",
        caption: "What the pass actually adds.",
        seconds: 5,
      },
      {
        title: "+0.52 ms",
        caption: "One pass at 4K, still 60 fps.",
        seconds: 4,
      },
    ],
    endTitle: "21 levels carry visible RT",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
  {
    id: "S4",
    name: "60 fps was the floor",
    kicker: "",
    accent: "#b39dff",
    beats: [
      {
        src: "assets/bench-fps.png",
        fit: "contain",
        caption: "60 fps, not a best case.",
        seconds: 5,
      },
      {
        src: "assets/bench-matrix.png",
        fit: "contain",
        caption: "4.89 ms of a 16.6 ms frame.",
        seconds: 5,
      },
      {
        src: "assets/courtyard-4k.jpg",
        caption: "Display-limited, not port-limited.",
        seconds: 4,
      },
    ],
    endTitle: "60.00 fps locked",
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
    name: "33 of 39",
    kicker: "coverage // 39 packages",
    accent: "#ff9f9f",
    beats: [
      {
        src: "assets/coverage.jpg",
        fit: "contain",
        caption: "33 of 39 shipped levels verified.",
        seconds: 6,
      },
      {
        title: "4 black · 2 stalled",
        caption: "Listed, not hidden.",
        seconds: 4,
      },
      {
        title: "Built on xboxrecomp",
        caption: "Open source, reproducible.",
        seconds: 4,
      },
    ],
    endTitle: "33 / 39 verified",
    endSub: "github.com/itrimble/escape-from-butcher-bay",
  },
];
