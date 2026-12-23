# HitLab setup

## Buy first

- **One** Arducam OV9281 USB camera, the **100fps** version. Wait on the second until the camera test passes and you have tried one-camera hitting.
- A sturdy tripod or light stand with a camera mount.
- Bright, flicker-free LED work lights if you are indoors. A 1 ms exposure needs far more light than normal video.
- White baseballs. The tracker looks for a ball brighter than what is behind it.

## 1. Test the camera (go or no-go)

Close HitLab, plug the camera straight into the Mac, then run from the `HitLab` folder:

```bash
build/hitlab-cli probe
```

It needs both PASS lines: at least 95 frames per second, and a 1 ms exposure that visibly takes effect. If exposure fails, do not buy the second camera yet.

## 2. Print the targets

Print [HitLab-targets.pdf](HitLab-targets.pdf) (US Letter), or use **Cameras > Print targets** in HitLab. Print at 100%, then check that the 100 mm line really is 100 mm. Glue the checkerboard to something flat, such as foam board.

## 3. Place the camera

- To one side of the ball's path, about 8 ft away and 2 to 3 ft toward the net from the tee.
- 6 to 7 ft high, tilted down 30 to 40 degrees. The tee and the flight toward the net must both be in the picture.
- Best on the side the batter faces, so the batter is behind the ball. For a mix of right- and left-handed hitters, check that the tee stays visible for both.
- A dark, plain background behind the ball's path works best.

**Safety:** this spot is where foul balls go. Put side netting or a guard in front of the camera, and keep other kids out of that area.

### Adding the second camera

Put it on the opposite side of the ball's path from the first, at about the same height and distance, so both look down and inward at the hitting area. Aim for their views to cross at roughly 90 degrees. That is what makes left/right direction a measurement instead of an estimate.

- **In a permanent room,** mount both high on opposite walls, near the ceiling. Fixed mounts are much less likely to get bumped than tripods.
- **If you move your setup around,** use two light stands or tripods clamped high, one on each side.
- **Both must see the ball on the tee.** Have your tallest hitter take their stance and check both pictures. HitLab will not say "Ready" if either view is blocked.
- **Check the background of each.** A white ball over light carpet or white walls is hard to pick out. Dark turf or cloth under the first several feet of flight helps.
- Plug the cameras into separate Mac ports, not a shared hub.

Calibrate the second camera's lens once, then repeat the floor markers and ball so both cameras are placed together.

## 4. Calibrate

Follow the steps in **Cameras**:

1. Turn the camera on and set 1 ms. If the picture is dark, raise the gain, then add light until the ball is bright white. More gain also adds grain, so use light first if you can.
2. Lens: hold up the checkerboard for 12 or more views. Needed once per camera, as long as you use the same USB port.
3. Floor markers: **T** where the tee goes, **F** about 40 inches toward center field, arrows both pointing to center field, on level ground. Type in the measured distance between centers.
4. Put the tee exactly where T was, add a ball, and click the ball in the picture.
5. **Start hitting.** Wait for "Ready", then swing.

At each new setup, repeat floor markers and ball. If a tripod gets bumped, do the same.

## What the numbers mean

- **Exit velocity and launch angle** are measured.
- **Distance** is estimated from physics. The net stops the ball, and spin is assumed, not measured.
- **Direction** is approximate with one camera and measured with two.

## Check accuracy

- Borrow a radar gun and compare 30 or more hits.
- **File > Show Swing Log** lists every time the ball left the tee and whether it counted, with the reason if not. A swing made before HitLab said "Ready" is not listed.
- Turn on "Save camera clips" to keep the raw frames of each swing, counted or not. Then `build/hitlab-cli replay <clip>` measures them again after any change. Clips can show the hitter; they stay in `~/Library/Application Support/HitLab/clips`.
