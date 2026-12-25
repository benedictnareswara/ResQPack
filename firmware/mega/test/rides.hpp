// Rides and crashes fed through the whole firmware. Every impact is at about 20 s,
// after enough riding to learn the posture.
#pragma once

#include "motion.hpp"

struct Ride {
  const char *name;
  bool isCrash;     // what a person watching would say
  bool shouldAlarm; // what the rule does; where the two differ, it is a known limit
  double seconds;
  Motion motion;
};

inline const std::vector<Ride> RIDES = {
    {"pothole, smooth road", false, false, 45,
     {.hits = {{20, 30, 5, UP}}, .shakes = {{0, 45, 0.1}}, .sways = {{0, 45, 4, 5}}}},
    {"pothole hit at an angle", false, false, 45,
     {.hits = {{20, 60, 7, {-1, 0.4, 1}}}, .shakes = {{0, 45, 0.1}}, .sways = {{0, 45, 4, 5}}}},
    {"potholes, rough road", false, false, 45,
     {.hits = {{20, 30, 5, UP}, {23, 25, 4, UP}, {27, 40, 7, UP}, {28, 20, 3.5, UP}},
      .shakes = {{0, 45, 0.45}}, .sways = {{0, 45, 4, 5}}}},
    {"pothole, then red light, idling, rider fidgets", false, false, 60,
     {.hits = {{20, 30, 8.5, UP}}, .pushes = {{22, 25, {-0.4, 0, 0}}},
      .shakes = {{0, 25, 0.1}, {25, 60, 0.06}}, .sways = {{0, 60, 5, 6}}}},
    {"speed bump, 5 g", false, false, 45,
     {.hits = {{20, 60, 4, UP}, {20.35, 60, 3, UP}}, .shakes = {{0, 45, 0.1}},
      .sways = {{0, 45, 4, 5}}}},
    {"hard braking over a bump", false, false, 45,
     {.hits = {{20.5, 30, 3.5, UP}}, .pushes = {{20, 23, {-0.9, 0, 0}}},
      .shakes = {{0, 45, 0.1}}, .sways = {{0, 45, 4, 5}}}},
    {"pothole, then into a sport crouch", false, false, 45,
     {.poses = {{0, UPRIGHT, 0}, {21, leaning(50), 1}}, .hits = {{20, 30, 5, UP}},
      .shakes = {{0, 45, 0.1}}, .sways = {{0, 45, 3, 5}}}},
    {"pothole while leaning through a long corner", false, false, 45,
     {.hits = {{20, 30, 5, UP}}, .pushes = {{18, 24, {0, 0, 0.3}}},
      .shakes = {{0, 45, 0.1}}, .sways = {{0, 45, 4, 5}}}},
    {"rider sits down hard on the parked bike, engine off", false, false, 60,
     {.hits = {{20, 40, 4, UP}}}},

    {"crash onto the side", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.7, ON_SIDE, 0.4}}, .hits = {{20, 25, 11, {0, -1, 0.3}}},
      .shakes = {{0, 20, 0.1}}, .sways = {{0, 20, 4, 5}}}},
    {"crash onto the side, rider writhing", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.7, ON_SIDE, 0.4}}, .hits = {{20, 25, 11, {0, -1, 0.3}}},
      .shakes = {{0, 20, 0.1}}, .sways = {{0, 20, 4, 5}, {21, 45, 12, 1.5}}}},
    {"low-side, 3.2 g, slides on for 2 s", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.6, ON_SIDE, 0.4}}, .hits = {{20, 50, 2.4, {0, -1, 0}}},
      .pushes = {{20.1, 22, {-0.5, 0, 0}}}, .shakes = {{0, 20, 0.1}, {20, 22, 0.2}},
      .sways = {{0, 20, 4, 5}}}},
    {"soft low-side, under 3 g", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.6, ON_SIDE, 0.4}}, .hits = {{20, 50, 1.6, {0, -1, 0}}},
      .shakes = {{0, 20, 0.05}}, .sways = {{0, 20, 4, 5}}}},
    {"high-side, thrown, lands twice", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {20.1, leaning(170), 0.6}, {21, leaning(100), 0.8}},
      .hits = {{20, 30, 6, {0, -1, 0}}, {20.75, 20, 18, {1, 0, -1}}, {21.6, 25, 7, {-1, 0, 0}}},
      .falls = {{20.05, 20.75}, {20.9, 21.6}}, .shakes = {{0, 20, 0.1}},
      .sways = {{0, 20, 4, 5}}}},
    {"crouched rider ends prone, motionless", true, true, 45,
     {.poses = {{0, CROUCHED, 0}, {19.8, PRONE, 0.4}}, .hits = {{20, 25, 7, {-1, 0, 0}}},
      .shakes = {{0, 20, 0.1}}, .sways = {{0, 20, 3, 5}, {21, 45, 0.7, 4}}}},
    {"severe hit, ends upright, motionless", true, true, 45,
     {.hits = {{20, 25, 14, {-1, 0, 0.2}}}, .shakes = {{0, 20, 0.1}},
      .sways = {{0, 20, 4, 5}, {21, 45, 0.7, 4}}}},
    {"crash 1.5 s after a pothole", true, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {21.2, ON_SIDE, 0.4}},
      .hits = {{20, 30, 5, UP}, {21.5, 25, 9, {0, -1, 0}}}, .shakes = {{0, 21.5, 0.1}},
      .sways = {{0, 21.5, 4, 5}}}},

    // Known limits.
    {"MISSED: hit, rider conscious, upright and moving", true, false, 45,
     {.hits = {{20, 25, 10, {-1, 0, 0.2}}}, .shakes = {{0, 20, 0.1}},
      .sways = {{0, 45, 6, 4}}}},
    {"MISSED: low-side that never reaches 2.5 g", true, false, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.6, ON_SIDE, 0.4}}, .hits = {{20, 50, 1.2, {0, -1, 0}}},
      .shakes = {{0, 20, 0.05}}, .sways = {{0, 20, 4, 5}}}},
    {"MISSED: crouched rider ends prone but keeps moving", true, false, 45,
     {.poses = {{0, CROUCHED, 0}, {19.8, PRONE, 0.4}}, .hits = {{20, 25, 7, {-1, 0, 0}}},
      .shakes = {{0, 20, 0.1}}, .sways = {{0, 20, 3, 5}, {21, 45, 8, 1.5}}}},
    {"FALSE ALARM: vest dropped on the floor", false, true, 45,
     {.poses = {{0, UPRIGHT, 0}, {19.7, ON_SIDE, 0.4}}, .hits = {{20, 8, 20, {0, -1, 0}}},
      .falls = {{19.55, 20}}}},
    {"FALSE ALARM: 9 g pothole, then parked and motionless", false, true, 60,
     {.hits = {{20, 30, 9, UP}}, .shakes = {{0, 24, 0.1}}, .sways = {{0, 24, 4, 5}}}},
};
