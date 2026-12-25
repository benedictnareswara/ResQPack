# Crash detection

How the vest decides that a rider has crashed, where the numbers come from, and what it gets
wrong. The rule is in `firmware/mega/src/crash_detector.cpp` and every threshold is in
`detection_config.hpp`.

**The thresholds are provisional.** They come from published measurements and have only been tried
on synthetic motion. This vest has never recorded a real crash, or a logged ride.

## Why a g-force threshold is not enough

One study measured 4.1 g over a speed bump on a motorcycle with gravity removed, about 5 g with it.
In the low-side falls it compares, the peak was between 1.5 and 3.1 g [1]. No threshold separates
those. What separates them is what happens next: a rider who hit a bump is still sitting up and
riding ten seconds later.

So an impact never raises an alarm. It starts an assessment, and the rider's posture decides.

## The rule

While riding, the detector keeps learning which way is up in the sensor's own axes. The board can be
mounted at any angle, and "upright" means however this rider sits on this bike.

An **impact** is any sample at 2.5 g or more. The posture from about ten seconds earlier becomes the
reference, and the alarm goes off if one of these follows:

| Case | Condition | Meant for |
|---|---|---|
| Down | 60° or more from the riding posture for 2 s, moving or not | Most falls |
| Slumped | 30° or more, and motionless for 10 s | A crouched rider who ends up face down, which is only about 45° of change |
| Severe | A peak of 8 g or more, and motionless for 10 s, at any angle | Thrown against something and left upright |
| Just switched on | An impact, then motionless for 10 s | No riding posture learned yet |

The posture or stillness has to begin within 10 s of the last impact. Otherwise the rider rode on.
Someone who was motionless and then got nudged can start over for up to a minute, so a helper's
hand does not cancel the alarm.

An alarm therefore comes 2 to 10 s after the vest comes to rest. Then the 5 s cancel window opens.

## Where the numbers come from

| Value | Basis |
|---|---|
| 2.5 g impact | Below the 2.8 g used by a published waist-worn fall detector [2]. The milder falls in [1] would still be missed. Being sensitive here is cheap, because an impact alone does not alarm. |
| 60° for 2 s | The same detector requires a posture past 60° for more than 75% of a 2 s window [2]. |
| 8 g severe | Landings in racing crashes measure 23 to 26 g [3][4]. Running already reaches about 8 g at the lower back [5], so 8 g never counts without the stillness. |
| 10 s motionless | A compromise. A published wearable emergency-call system waits 20 s [5]. |
| 30°, and the stillness limits | Engineering judgement. These need recordings most of all. |
| ±16 g, 94 Hz filter, 200 Hz sampling | Sensor settings from the register map [6]. The part powers up asleep at ±2 g, where one axis cannot read more than 2 g. |

## Synthetic rides

`make -C firmware/mega/test` runs the real `setup()` and `loop()` against a simulated MPU6050 that
has the real part's ranges, clipping, sleep mode and power loss. `rides.hpp` holds the motion.

These columns count alarms over 40 runs of each ride, with the impact shifted by 2.5 ms each time.
The first release sampled every 100 ms at ±2 g and looked for 2.5 g followed by less than 1.2 g within
500 ms.

| Ride | First release | This rule |
|---|---|---|
| Pothole on a smooth road | 0 | 0 |
| Pothole hit at an angle | **20** | 0 |
| 5 g speed bump | 0 | 0 |
| Crash onto the side | **7** | 40 |
| Low-side, 3.2 g, slides for 2 s | **0** | 40 |
| High-side, lands twice | **7** | 40 |
| Crouched rider ends face down, motionless | **0** | 40 |
| Severe hit, left upright and motionless | **9** | 40 |

The first release passed the straight-on pothole by accident: the hit was clipped at 2 g and never
reached its threshold. With a wider range and faster sampling, the old rule alarmed on every pothole.

This table shows that the code does what the rule says. It is not a detection rate.

## Known limits

It misses:

- a rider who is hurt but upright and moving. The button is for them.
- a fall that never reaches 2.5 g
- a crouched rider who ends face down and keeps moving, or lies against a vibrating engine
- a crash that also cuts the vest's power

It alarms without a crash when:

- the vest is dropped on the floor, or knocked about while being put on
- the rider hits a pothole at more than 8 g, then parks and sits perfectly still
- the rider stops after a bump and stays bent forward past 60° for a few seconds

One press of the button cancels an alert, and an accidental press by a sliding body counts. Readings
stop at 16 g per axis, so the reported peak of a severe crash is a lower bound.

## What would validate it

1. Log raw 200 Hz data over ordinary rides: potholes, bumps, hard braking, red lights, getting on and
   off. Count alarms per hour.
2. Record a person lying still and breathing, and a rider sitting on an idling bike. The stillness
   limits sit between those two.
3. Drop a weighted dummy wearing the vest onto its side, front and back.

## Sources

1. R. L. Gouvea, monograph, University of São Paulo, 2018.
   <https://repositorio.usp.br/directbitstream/c7b9e50c-f089-4b36-a907-d6b50b5b8d89/Rodrigo%20Lara%20Gouvea%20-%20monografia.pdf>
2. F. Bagalà et al., "Evaluation of accelerometer-based fall detection algorithms on real-world
   falls", PLoS ONE, 2012. <https://pmc.ncbi.nlm.nih.gov/articles/PMC3353905>
3. MotoGP, Alex Márquez high-side crash data, 2020.
   <https://www.motogp.com/en/news/2020/11/17/alpinestars-release-alex-marquez-highside-crash-data/357536>
4. Autosport, Marc Márquez Thailand crash analysis.
   <https://www.autosport.com/motogp/news/marquezs-thailand-motogp-crash-analysed-481s-and-a-26g-landing-4987787/4987787/>
5. S. Gelmini et al., "Analysis and development of an automatic eCall algorithm for wearable
   devices", Politecnico di Milano.
   <https://re.public.polimi.it/bitstream/11311/1062348/2/DAirLab_conf_v1.pdf>
6. InvenSense, MPU-6000/6050 Register Map, RM-MPU-6000A.
   <https://shop.cpu.com.tw/upload/2013/03/RM-MPU-6000A.pdf>
