import React from "react";
import {Composition} from "remotion";
import {Post, PostProps, totalSeconds} from "./Post";
import {stories} from "./stories";

const FPS = 30;

/**
 * One story, two cuts. X renders 16:9 and 1:1 natively; both are driven by the
 * same beats so the posts cannot drift apart.
 */
export const RemotionRoot: React.FC = () => {
  return (
    <>
      {stories.map((story) => {
        const duration = ({props}: {props: PostProps}) => ({
          durationInFrames: Math.round(totalSeconds(props) * FPS),
        });
        return (
          <React.Fragment key={story.id}>
            <Composition
              id={`${story.id}Wide`}
              component={Post}
              fps={FPS}
              width={1280}
              height={720}
              defaultProps={story}
              calculateMetadata={duration}
            />
            <Composition
              id={`${story.id}Square`}
              component={Post}
              fps={FPS}
              width={1080}
              height={1080}
              defaultProps={story}
              calculateMetadata={duration}
            />
          </React.Fragment>
        );
      })}
    </>
  );
};
