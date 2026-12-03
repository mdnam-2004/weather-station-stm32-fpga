"""3D-printable enclosure for the monitoring station (CadQuery 2.x).

Run:  python enclosure.py      All dimensions in mm.

The case was sized for the first carrier PCB (148.6 x 92.7 mm, single layer). The
compact v1.1 board (98.8 x 94.5 mm) mounts on an adapter plate that uses the same
four standoffs. The sensor bay sits behind the PCB so that no edge exceeds 170 mm.

Axes: X = case length, Y = depth (large Y = front face with the display), Z = height.

Outputs (next to this script):
  enclosure_body.step/.stl       body, printed open side up
  enclosure_lid.step/.stl        lid, flipped for printing
  enclosure_adapter.step/.stl    adapter plate for the compact PCB, flipped for printing
  enclosure_assembly.step        coloured assembly with the compact PCB
"""
import os

import cadquery as cq

OUT = os.path.dirname(os.path.abspath(__file__))

# ---------------- Main parameters ----------------
T = 2.4            # Wall thickness
TF = 2.4           # Floor thickness
TL = 2.4           # Lid thickness
PCB_W, PCB_H = 148.59, 92.71   # Original PCB outline
PCB_GAP = 1.5      # PCB to wall clearance
BAY_D = 36.0       # Sensor bay depth (behind the PCB, along Y)
DIV_T = 2.0        # Divider between the electronics and the sensor bay
H_IN = 60.0        # Inner height (floor to rim)
STANDOFF_H = 6.0   # PCB standoffs
STANDOFF_D = 7.0
PILOT_D = 2.6      # Pilot hole for M3 self-tapping screws
MH = [(3.302, 3.302), (145.288, 3.302), (3.302, 89.408), (145.288, 89.408)]  # PCB mounting holes

# 1.8" ST7735S TFT module (8-pin red board, landscape)
TFT_MOD_W, TFT_MOD_H = 58.0, 34.0   # Module PCB
TFT_WIN_W, TFT_WIN_H = 37.0, 30.0   # Window (active area 35.04 x 28.03 + margin)
TFT_CX = 76.0      # Window centre X (from the inner left wall)
TFT_CZ = 36.0      # Window centre Z (from the inner floor)
LED_D = 5.2        # 5 mm LEDs
LED_PITCH = 20.0
LED_CZ = 13.0
# USB-C panel jack (12 mm thread) and KCD1 10 x 15 rocker switch on the left wall (X = 0)
TYPEC_D = 12.3
TYPEC_Y, TYPEC_Z = 22.0 + 38.0, 40.0
KCD_W, KCD_H = 9.4, 13.6            # Cut-out (the 10.5 x 15 bezel covers it)
KCD_Y, KCD_Z = 50.0 + 38.0, 40.0
KCD_WALL = 1.6                      # Locally thinned wall so the switch clips engage
# Sensors
DUST_L, DUST_W, DUST_H = 46.0, 30.0, 17.6   # GP2Y1010AU0F
MQ_PCB_W, MQ_PCB_L = 22.0, 32.0             # MQ135 module
DHT_PCB_W = 13.0                            # 3-pin DHT11 module (PCB width)
CLR = 0.4

X_IN = PCB_GAP + PCB_W + PCB_GAP
Y_IN = BAY_D + DIV_T + PCB_GAP + PCB_H + PCB_GAP
PCB_Y0 = BAY_D + DIV_T + PCB_GAP      # PCB corner Y (inner coordinates)
XO, YO = X_IN + 2 * T, Y_IN + 2 * T
HB = TF + H_IN


def blk(x0, x1, y0, y1, z0, z1):
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def cyl_z(x, y, z0, h, d):
    return cq.Workplane("XY").circle(d / 2).extrude(h).translate((x, y, z0))


def cyl_x(x0, y, z, h, d):
    return cq.Workplane("YZ").circle(d / 2).extrude(h).translate((x0, y, z))


def cyl_y(x, y0, z, h, d):
    # Cylinder along Y, from y0 - h to y0
    return cq.Workplane("XZ").circle(d / 2).extrude(-h).translate((x, y0 - h, z))


# Inner coordinates (ix, iy, iz) -> absolute
def ax(ix): return T + ix
def ay(iy): return T + iy
def az(iz): return TF + iz


# ---------------- Body ----------------
base = blk(0, XO, 0, YO, 0, HB).cut(blk(T, XO - T, T, YO - T, TF, HB + 1))
base = base.edges("|Z").fillet(3.0)

# Sensor bay divider with a cable slot at the top
dy0v = ay(BAY_D)
base = base.union(blk(T, XO - T, dy0v, dy0v + DIV_T, TF, HB - 3.0))
base = base.cut(blk(ax(55), ax(100), dy0v - 1, dy0v + DIV_T + 1, az(H_IN - 22), HB))

# PCB standoffs
for (px, py) in MH:
    cx, cy = ax(PCB_GAP + px), ay(PCB_Y0 + py)
    base = base.union(cyl_z(cx, cy, TF - 0.01, STANDOFF_H + 0.01, STANDOFF_D))
    base = base.cut(cyl_z(cx, cy, TF + 0.8, STANDOFF_H, PILOT_D))

# Lid screw bosses: full height in the two rear corners (sensor bay), hanging bosses
# in the two front corners (clear of the PCB)
BOSS = 8.0
boss_pts = []
for (x0, x1) in [(0, BOSS), (X_IN - BOSS, X_IN)]:
    base = base.union(blk(ax(x0), ax(x1), ay(0), ay(BOSS), TF, HB - 3.0))
    boss_pts.append((ax((x0 + x1) / 2), ay(BOSS / 2)))
    # Hanging boss with a 45 deg chamfer underneath: prints without support
    hb = blk(ax(x0), ax(x1), ay(Y_IN - BOSS), ay(Y_IN), az(30), HB - 3.0)
    wedge = (cq.Workplane("YZ").polyline([(0, 0), (BOSS, 0), (BOSS, -BOSS)]).close()
             .extrude(x1 - x0).translate((ax(x0), ay(Y_IN - BOSS), az(30))))
    base = base.union(hb).union(wedge)
    boss_pts.append((ax((x0 + x1) / 2), ay(Y_IN - BOSS / 2)))
for (bx, by) in boss_pts:
    base = base.cut(cyl_z(bx, by, HB - 17.0, 18, PILOT_D))

# ---------------- Front face (Y = YO): display and LEDs ----------------
wx, wz = ax(TFT_CX), az(TFT_CZ)
win = blk(wx - TFT_WIN_W / 2, wx + TFT_WIN_W / 2, YO - T - 1, YO + 1, wz - TFT_WIN_H / 2, wz + TFT_WIN_H / 2)
base = base.cut(win)
# Outer chamfer around the window
cham = (cq.Workplane("XZ").rect(TFT_WIN_W + 3.0, TFT_WIN_H + 3.0)
        .workplane(offset=1.2).rect(TFT_WIN_W, TFT_WIN_H).loft()
        .translate((wx, YO + 0.001, wz)))
base = base.cut(cham)
# TFT module rails: continuous on top, only at the ends below to leave room for the LEDs
rail_d = 5.0
ry1 = YO - T
mz0, mz1 = wz - TFT_MOD_H / 2 - CLR, wz + TFT_MOD_H / 2 + CLR
base = base.union(blk(wx - 40, wx + 40, ry1 - rail_d, ry1, mz1, mz1 + 2.0))
for sx in (-1, 1):
    x_in, x_out = wx + sx * 18, wx + sx * 40
    base = base.union(blk(min(x_in, x_out), max(x_in, x_out), ry1 - rail_d, ry1, mz0 - 2.0, mz0))
# LED holes
for sx in (-0.5, 0.5):
    base = base.cut(cyl_y(wx + sx * LED_PITCH, YO + 1, az(LED_CZ), T + 2, LED_D))

# ---------------- Left wall (X = 0): USB-C jack and power switch ----------------
base = base.cut(cyl_x(-1, ay(TYPEC_Y), az(TYPEC_Z), T + 2, TYPEC_D))
base = base.cut(blk(KCD_WALL, T + 0.01, ay(KCD_Y) - 10, ay(KCD_Y) + 10, az(KCD_Z) - 12, az(KCD_Z) + 12))
base = base.cut(blk(-1, T + 1, ay(KCD_Y) - KCD_W / 2, ay(KCD_Y) + KCD_W / 2, az(KCD_Z) - KCD_H / 2, az(KCD_Z) + KCD_H / 2))

# ---------------- Sensor bay (rear, Y = 0 .. BAY_D) ----------------
# 1) GP2Y1010 dust sensor lying on two 3 mm rails (46 mm side along X) with its air hole
#    vertical; floor slots below and lid slots above give a straight air path.
DUST_CX = 30.0
dcy = ay(BAY_D / 2)
dx0_, dx1_ = ax(DUST_CX - DUST_L / 2 - CLR), ax(DUST_CX + DUST_L / 2 + CLR)
dy0, dy1 = dcy - DUST_W / 2 - CLR, dcy + DUST_W / 2 + CLR
for ys in (dy0, dy1 - 3.0):
    base = base.union(blk(dx0_, dx1_, ys, ys + 3.0, TF - 0.01, TF + 3.0))            # Support rails
for (xa, xb) in [(dx0_ - 2, dx0_), (dx1_, dx1_ + 2)]:                                # End stops
    for (ya, yb) in [(dy0 - 2, dy0 + 8), (dy1 - 8, dy1 + 2)]:
        base = base.union(blk(xa, xb, ya, yb, TF - 0.01, TF + 10.0))
SLOT = 2.2
x = dx0_ + 4.5
while x + SLOT < dx1_ - 4.0:
    base = base.cut(blk(x, x + SLOT, dy0 + 4, dy1 - 4, -1, TF + 0.5))
    x += SLOT + 2.3

# 2) MQ135 slides into two vertical rails on the rear wall, sensor cap facing the rear grille
MQ_CX = 82.0
mq_xc = ax(MQ_CX)
yw0 = T                          # Inner face of the rear wall
pcb_y = yw0 + 17.0               # Module PCB plane 17 mm from the wall (sensor cap ~15 mm)
mq_z0, mq_z1 = az(22.0), az(22.0 + MQ_PCB_L + 2)
for s_ in (-1, 1):
    face = mq_xc + s_ * (MQ_PCB_W / 2 - 1.2)
    groove = mq_xc + s_ * (MQ_PCB_W / 2 + CLR)
    xa, xb = sorted((face, face + s_ * 5.0))
    base = base.union(blk(xa, xb, yw0, pcb_y + 3.0, mq_z0, mq_z1))
    ga, gb = sorted((face - s_ * 0.01, groove))
    base = base.cut(blk(ga, gb, pcb_y - 1.0, pcb_y + 1.0, mq_z0 + 2.0, mq_z1 + 1))
for k in range(-3, 4):
    xx = mq_xc + k * 3.6
    base = base.cut(blk(xx - 1.0, xx + 1.0, -1, T + 1, mq_z0 + 6, mq_z1 - 6))

# 3) DHT11 slides into two rails on the rear wall, sensing face towards the rear slots
DHT_CX = 118.0
dht_xc = ax(DHT_CX)
dpcb_y = yw0 + 7.0               # Module PCB 7 mm from the wall (DHT11 body is 5.5 mm thick)
dz0, dz1 = az(30.0), az(H_IN - 4.0)
for s_ in (-1, 1):
    face = dht_xc + s_ * (DHT_PCB_W / 2 - 1.2)
    groove = dht_xc + s_ * (DHT_PCB_W / 2 + CLR)
    xa, xb = sorted((face, face + s_ * 4.0))
    base = base.union(blk(xa, xb, yw0, dpcb_y + 3.0, dz0, dz1))
    ga, gb = sorted((face - s_ * 0.01, groove))
    base = base.cut(blk(ga, gb, dpcb_y - 1.0, dpcb_y + 1.0, dz0 + 2.0, dz1 + 1))
for k in range(-2, 3):
    xx = dht_xc + k * 2.6
    base = base.cut(blk(xx - 0.8, xx + 0.8, -1, T + 1, dz0 + 4, dz1 - 4))

# 4) Low air inlets in the rear wall (below MQ135 / DHT11) and in both bay side walls
for k in range(10):
    xx = ax(62 + k * 7.0)
    base = base.cut(blk(xx, xx + 2.4, -1, T + 1, az(4), az(16)))
for xw_ in (-1, XO - T - 1):
    for k in range(3):
        yy = ay(BOSS + 4 + k * 7.0)
        base = base.cut(blk(xw_, xw_ + T + 2, yy, yy + 2.4, az(4), az(14)))

# 5) Electronics bay vents (right wall, high)
for k in range(9):
    yy = ay(PCB_Y0 + 8 + k * 9.0)
    base = base.cut(blk(XO - T - 1, XO + 1, yy, yy + 2.4, az(H_IN - 16), az(H_IN - 6)))

# ---------------- Lid ----------------
lid = blk(0, XO, 0, YO, 0, TL).edges("|Z").fillet(3.0)
LIP_H, LIP_T, LIP_C = 2.5, 1.6, 0.35
lip = blk(T + LIP_C, XO - T - LIP_C, T + LIP_C, YO - T - LIP_C, -LIP_H, 0.01)
lip = lip.cut(blk(T + LIP_C + LIP_T, XO - T - LIP_C - LIP_T, T + LIP_C + LIP_T, YO - T - LIP_C - LIP_T, -LIP_H - 1, 1))
for (bx, by) in boss_pts:
    lip = lip.cut(blk(bx - 6, bx + 6, by - 6, by + 6, -LIP_H - 1, 1))
lid = lid.union(lip)
for (bx, by) in boss_pts:
    lid = lid.cut(cyl_z(bx, by, -LIP_H - 1, TL + LIP_H + 2, 3.4))
    lid = lid.cut(cq.Workplane("XY").circle(1.7).workplane(offset=1.6).circle(3.3).loft().translate((bx, by, TL - 1.6 + 0.001)))
# Air outlets above the sensor bay (over the MQ135 and the dust sensor)
for k in range(5):
    yy = ay(6 + k * 5.0)
    lid = lid.cut(blk(ax(BOSS + 6), ax(X_IN - BOSS - 6), yy, yy + 2.2, -1, TL + 1))
# Vents above the electronics bay
for k in range(12):
    xx = ax(40 + k * 7.0)
    lid = lid.cut(blk(xx, xx + 2.2, ay(PCB_Y0 + 20), ay(PCB_Y0 + 60), -1, TL + 1))

# ---------------- Adapter plate for the compact 98.8 x 94.5 mm PCB ----------------
# The plate has the outline and holes of the original PCB and screws onto the existing
# standoffs with countersunk M3 screws. The compact board sits centred on four corner pads;
# the open area underneath leaves room for solder joints and component leads.
SB_W, SB_H = 98.806, 94.488                      # Compact PCB (Altium: 3890 x 3720 mil)
SB_MH = [(3.048, 3.048), (95.758, 3.048), (3.048, 91.948), (95.758, 91.948)]
SB_X0 = (PCB_W - SB_W) / 2                       # Compact PCB corner in original PCB coordinates
SB_Y0 = (PCB_H - SB_H) / 2                       # About -0.9 mm: overhangs 0.9 mm per side, 0.6 mm wall clearance left
AD_T = 2.0                                       # Plate thickness: top face at Z = TF + 6 + 2 = 10.4 (original: 10.0)
AD_BOSS_D, AD_BOSS_DOWN = 5.6, 5.0               # Screw bosses for the compact PCB, hanging below the plate
AD_PAD = 8.0                                     # Square pad under each corner of the compact PCB
AD_RIM = 1.8                                     # Compact PCB overlaps the plate rim by 1.8 mm left and right
z0 = TF + STANDOFF_H


def pxy(px, py):
    return ax(PCB_GAP + px), ay(PCB_Y0 + py)


X0a, Y0a = pxy(0, 0)
adapter = blk(X0a, X0a + PCB_W, Y0a, Y0a + PCB_H, z0, z0 + AD_T).edges("|Z").fillet(2.0)
# Opening under the compact PCB, except the four corner pads
wx0, wx1 = SB_X0 + AD_RIM, SB_X0 + SB_W - AD_RIM
wy0, wy1 = 2.0, PCB_H - 2.0
win = blk(pxy(wx0, 0)[0], pxy(wx1, 0)[0], pxy(0, wy0)[1], pxy(0, wy1)[1], z0 - 1, z0 + AD_T + 1)
for (mx, my) in SB_MH:
    cx, cy = pxy(SB_X0 + mx, SB_Y0 + my)
    win = win.cut(blk(cx - AD_PAD / 2 - 1, cx + AD_PAD / 2 + 1, cy - AD_PAD / 2 - 1, cy + AD_PAD / 2 + 1, z0 - 2, z0 + AD_T + 2))
adapter = adapter.cut(win)
# Weight-saving cut-outs on both sides (also used for cable routing)
for (xa, xb) in [(7.0, SB_X0 - 4.0), (SB_X0 + SB_W + 4.0, PCB_W - 7.0)]:
    adapter = adapter.cut(blk(pxy(xa, 0)[0], pxy(xb, 0)[0], pxy(0, 9.0)[1], pxy(0, PCB_H - 9.0)[1], z0 - 1, z0 + AD_T + 1))
# Countersunk M3 holes to the case standoffs
for (px, py) in MH:
    cx, cy = pxy(px, py)
    adapter = adapter.cut(cyl_z(cx, cy, z0 - 1, AD_T + 2, 3.4))
    adapter = adapter.cut(cq.Workplane("XY").circle(1.7).workplane(offset=1.7).circle(3.4).loft().translate((cx, cy, z0 + AD_T - 1.7 + 0.001)))
# Screw bosses for the compact PCB: hanging below the plate, 2.6 mm pilot through
for (mx, my) in SB_MH:
    cx, cy = pxy(SB_X0 + mx, SB_Y0 + my)
    adapter = adapter.union(cyl_z(cx, cy, z0 - AD_BOSS_DOWN, AD_BOSS_DOWN + 0.01, AD_BOSS_D))
    adapter = adapter.cut(cyl_z(cx, cy, z0 - AD_BOSS_DOWN - 1, AD_BOSS_DOWN + AD_T + 2, PILOT_D))
# Orientation mark engraved on the top face
adapter = adapter.cut(cq.Workplane("XY").text("FRONT", 5, -0.6, kind="bold").translate((pxy(12, 0)[0], pxy(0, PCB_H - 5.0)[1], z0 + AD_T)))

# ---------------- Export ----------------
lid_print = lid.rotate((0, 0, 0), (1, 0, 0), 180).translate((0, YO, TL))   # Lid flipped for printing
cq.exporters.export(base, os.path.join(OUT, "enclosure_body.stl"), tolerance=0.05, angularTolerance=0.2)
cq.exporters.export(lid_print, os.path.join(OUT, "enclosure_lid.stl"), tolerance=0.05, angularTolerance=0.2)
cq.exporters.export(base, os.path.join(OUT, "enclosure_body.step"))
cq.exporters.export(lid_print, os.path.join(OUT, "enclosure_lid.step"))
assy = cq.Assembly()
assy.add(base, name="body", color=cq.Color(0.85, 0.85, 0.85))
assy.add(lid.translate((0, 0, HB)), name="lid", color=cq.Color(0.3, 0.5, 0.8))
assy.add(adapter, name="adapter", color=cq.Color(0.9, 0.6, 0.2))
sb = blk(pxy(SB_X0, 0)[0], pxy(SB_X0 + SB_W, 0)[0], pxy(0, SB_Y0)[1], pxy(0, SB_Y0 + SB_H)[1], z0 + AD_T, z0 + AD_T + 1.6)
for (mx, my) in SB_MH:
    cx, cy = pxy(SB_X0 + mx, SB_Y0 + my)
    sb = sb.cut(cyl_z(cx, cy, z0, 5, 3.2))
assy.add(sb, name="pcb", color=cq.Color(0.2, 0.55, 0.25))
assy.save(os.path.join(OUT, "enclosure_assembly.step"))
adapter_print = adapter.rotate((0, 0, 0), (1, 0, 0), 180).translate((0, 0, z0 + AD_T))   # Top face down
cq.exporters.export(adapter_print, os.path.join(OUT, "enclosure_adapter.stl"), tolerance=0.05, angularTolerance=0.2)
cq.exporters.export(adapter_print, os.path.join(OUT, "enclosure_adapter.step"))
print("Adapter: top face Z=%.2f, compact PCB corner (%.2f, %.2f) in original PCB coordinates" % (z0 + AD_T, SB_X0, SB_Y0))
print("Outer size: %.1f x %.1f x %.1f mm (body %.1f + lid %.1f)" % (XO, YO, HB + TL, HB, TL))
print("PCB corner (MH1) at X=%.2f Y=%.2f, standoff top Z=%.2f" % (ax(PCB_GAP), ay(PCB_Y0), TF + STANDOFF_H))
