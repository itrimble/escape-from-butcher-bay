import React from "react";
import {
  AbsoluteFill,
  Easing,
  Img,
  OffthreadVideo,
  Sequence,
  interpolate,
  staticFile,
  useCurrentFrame,
  useVideoConfig,
} from "remotion";

export type Beat = {
  /** Path under public/, e.g. "assets/menu.jpg". Omit for a text card. */
  src?: string;
  /** Card headline. Only used when `src` is omitted. */
  title?: string;
  /** One line, at most six words per line, two lines max. */
  caption: string;
  seconds: number;
  /** "cover" crops to fill; "contain" letterboxes (charts, tall grids). */
  fit?: "cover" | "contain";
  /** Play `src` as video (muted) instead of drawing it as a still. */
  video?: boolean;
};

export type PostProps = {
  kicker: string;
  beats: Beat[];
  endTitle: string;
  endSub: string;
  /** Hex accent for the kicker and the end-card rule. */
  accent: string;
};

export const defaultPost: PostProps = {
  kicker: "butcher bay // native metal",
  beats: [
    {
      src: "assets/menu.jpg",
      caption: "F2: every level, four chapters",
      seconds: 4,
    },
    {
      src: "assets/menu-act4.jpg",
      caption: "Pick one. It loads in place.",
      seconds: 4,
    },
    {
      src: "assets/cryo.jpg",
      caption: "Selecting a level from the menu",
      seconds: 4,
    },
    {
      src: "assets/rt-composited.jpg",
      caption: "Hybrid ray-traced shadows",
      seconds: 5,
    },
  ],
  endTitle: "Native Metal · 4K output",
  endSub: "github.com/itrimble/escape-from-butcher-bay",
  accent: "#7fd4ff",
};

const FADE_FRAMES = 8;
const END_SECONDS = 3;

export const totalSeconds = (props: PostProps): number =>
  props.beats.reduce((sum, beat) => sum + beat.seconds, 0) + END_SECONDS;

const Caption: React.FC<{text: string}> = ({text}) => {
  return (
    <div
      style={{
        position: "absolute",
        left: "5%",
        right: "5%",
        bottom: "8%",
        color: "#f4f7fb",
        fontSize: 40,
        fontWeight: 700,
        lineHeight: 1.15,
        textShadow: "0 2px 18px rgba(0,0,0,0.7)",
      }}
    >
      {text}
    </div>
  );
};

const Card: React.FC<{title: string; accent: string}> = ({title, accent}) => {
  return (
    <AbsoluteFill
      style={{
        backgroundColor: "#07090d",
        justifyContent: "center",
        alignItems: "center",
        padding: "0 10%",
      }}
    >
      <div
        style={{
          width: 84,
          height: 6,
          borderRadius: 3,
          backgroundColor: accent,
          marginBottom: 26,
        }}
      />
      <div
        style={{
          color: "#f4f7fb",
          fontSize: 64,
          fontWeight: 800,
          textAlign: "center",
          lineHeight: 1.1,
        }}
      >
        {title}
      </div>
    </AbsoluteFill>
  );
};

const BeatView: React.FC<{beat: Beat; accent: string; first: boolean}> = ({beat, accent, first}) => {
  const frame = useCurrentFrame();
  const {fps} = useVideoConfig();
  const duration = Math.max(1, Math.round(beat.seconds * fps));
  const opacity = first
    ? interpolate(frame, [0, FADE_FRAMES], [0, 1], {extrapolateRight: "clamp"})
    : 1;
  const fit = beat.fit ?? "cover";
  const scale = interpolate(frame, [0, duration], [1.02, 1.08], {
    extrapolateRight: "clamp",
    easing: Easing.out(Easing.quad),
  });

  return (
    <AbsoluteFill style={{opacity}}>
      {beat.src ? (
        beat.video ? (
          <OffthreadVideo
            src={staticFile(beat.src)}
            muted
            style={{width: "100%", height: "100%", objectFit: fit}}
          />
        ) : (
          <Img
            src={staticFile(beat.src)}
            style={{
              width: "100%",
              height: "100%",
              objectFit: fit,
              transform: fit === "cover" ? `scale(${scale})` : undefined,
            }}
          />
        )
      ) : (
        <Card title={beat.title ?? ""} accent={accent} />
      )}
      <AbsoluteFill
        style={{
          background:
            "linear-gradient(to top, rgba(0,0,0,0.8) 0%, rgba(0,0,0,0.25) 32%, rgba(0,0,0,0) 55%)",
        }}
      />
      <Caption text={beat.caption} />
    </AbsoluteFill>
  );
};

const Kicker: React.FC<{text: string; accent: string}> = ({text, accent}) => {
  if (!text) {
    return null;
  }
  return (
    <div
      style={{
        position: "absolute",
        left: "5%",
        top: "6%",
        color: accent,
        fontSize: 18,
        fontWeight: 700,
        letterSpacing: 2,
        textTransform: "uppercase",
      }}
    >
      {text}
    </div>
  );
};

const EndCard: React.FC<{title: string; sub: string; accent: string}> = ({
  title,
  sub,
  accent,
}) => {
  const frame = useCurrentFrame();
  const opacity = interpolate(frame, [0, 12], [0, 1], {
    extrapolateRight: "clamp",
  });

  return (
    <AbsoluteFill
      style={{
        backgroundColor: "#07090d",
        justifyContent: "center",
        alignItems: "center",
        opacity,
      }}
    >
      <div
        style={{
          width: 84,
          height: 6,
          borderRadius: 3,
          backgroundColor: accent,
          marginBottom: 28,
        }}
      />
      <div style={{color: "#f4f7fb", fontSize: 56, fontWeight: 800}}>
        {title}
      </div>
      <div style={{color: "#93a1b3", fontSize: 26, marginTop: 14}}>{sub}</div>
    </AbsoluteFill>
  );
};

/**
 * The whole post: N beats with burned-in captions, then an end card. Stills get
 * a slow push; cuts fade over eight frames. No audio, by design.
 */
export const Post: React.FC<PostProps> = ({
  kicker,
  beats,
  endTitle,
  endSub,
  accent,
}) => {
  const {fps} = useVideoConfig();
  const layout: {beat: Beat; from: number; frames: number}[] = [];
  let from = 0;

  for (const beat of beats) {
    const frames = Math.max(1, Math.round(beat.seconds * fps));
    layout.push({beat, from, frames});
    from += frames;
  }
  const endFrames = Math.max(1, Math.round(END_SECONDS * fps));

  return (
    <AbsoluteFill
      style={{
        backgroundColor: "#07090d",
        fontFamily: "Arial, Helvetica, sans-serif",
      }}
    >
      {layout.map(({beat, from: start, frames}, index) => (
        <Sequence key={`${beat.src ?? beat.title}-${index}`} from={start} durationInFrames={frames}>
          <BeatView beat={beat} accent={accent} first={index === 0} />
        </Sequence>
      ))}
      <Sequence from={from} durationInFrames={endFrames}>
        <EndCard title={endTitle} sub={endSub} accent={accent} />
      </Sequence>
      <Kicker text={kicker} accent={accent} />
    </AbsoluteFill>
  );
};
