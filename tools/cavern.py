"""The first cave, drawn as one shoreline and two interior rock spurs.
Coordinates are (east, depth from the entrance). Geometry is baked offline.
"""
from math import cos, sin, hypot, ceil, exp
from random import Random

# The mouth hooks east into the first gallery. The west path climbs past
# a shelf, while the low path curls around the other end of the same ridge.
shore = [
    (-1.5,-.5),(-1.6,2),(-.5,4),(-.3,6),(-1.6,8),(-5,9),
    (-8,11),(-11,10),(-14,7),(-17,6.5),(-20,8),(-21,11),
    (-24,14),(-23,17),(-21,19),(-19,20),(-19.5,23),(-23,26),
    (-24,30),(-22,33),(-21,36),(-17,37.5),(-13,36),(-10,33),
    (-9,30),(-6,30),(-4,32),(-3,36),(1,38),(5,37),(7.5,34),
    (7,30),(5,28),(1,26),(.5,23),(3,21),(7,19),(8,16),(6,13),
    (6.5,10),(4,8),(3.6,5),(1.6,2),(1.5,-.5)
]
ridge = [
    (-4,16),(-8,15),(-12,14),(-15,16),(-14,19),(-15,23),
    (-17,25),(-16,27),(-12,26),(-9,24),(-6,24.5),(-4,23),
    (-5,20),(-2.5,18)
]
needle = [(1,12),(2.3,12.4),(3.2,14),(2.4,15.3),(.6,14.5)]
rings = [shore, ridge, needle]
# Low point at the first fork, high western shelf, another dip on the
# far side, then an uphill approach to the last fight.
grades = [(-1,0),(2,0),(9,-.58),(14,-.58),(23,.48),(28,.26),(37,1.12)]

def height(x,d):
    for (a,y),(b,z) in zip(grades,grades[1:]):
        if d <= b:
            t = max(0,(d-a)/(b-a))
            h = y + (z-y)*t*t*(3-2*t)
            break
    else:
        h = grades[-1][1]
    return h + 1.35*exp(-((x+18)/6)**2-((d-14)/8)**2) - .63*exp(-((x+18)/6)**2-((d-31)/5)**2)

def inside(points,x,d):
    odd = False
    for (a,b),(c,e) in zip(points,points[1:]+points[:1]):
        if (b>d) != (e>d) and x < a+(d-b)*(c-a)/(e-b):
            odd = not odd
    return odd

def build(Part, torch, save):
    rng = Random(291)
    floor = Part()
    stone = Part()
    def face(x,d):
        return floor.vertex((x,height(x,d),-d))

    for i in range(-52,19):
        for j in range(-1,79):
            x,d = i*.5,j*.5
            if not inside(shore,x+.25,d+.25) or any(inside(r,x+.25,d+.25) for r in rings[1:]):
                continue
            tint = rng.choice(["755641","795a42","74523c","75523d","684e40"])
            if height(x,d)<-.4:
                tint = rng.choice(["51494a","534745","5a504d"])
            floor.face([face(x,d),face(x+.5,d),face(x+.5,d+.5),face(x,d+.5)],tint)
    floor.build(0, height)

    def fracture(v):
        v.x += .22*v.y
        v.y = min(.78,v.y)
        return v*rng.uniform(.9,1.06)

    def rock(x,d,r,h,tint,detail=1):
        stone.gem((x,height(x,d)+.15*h,-d),(r,h,r*.94),tint,detail,fracture)

    for index,ring in enumerate(rings):
        path = ring if index==0 else ring+[ring[0]]
        for (a,b),(c,e) in zip(path,path[1:]):
            length = hypot(c-a,e-b)
            nx,nd = (e-b)/length,(a-c)/length
            if inside(ring,(a+c)/2+nx*.1,(b+e)/2+nd*.1) != (index!=0):
                nx,nd = -nx,-nd
            steps = ceil(length/.72)
            for k in range(steps):
                x,d = a+(c-a)*k/steps,b+(e-b)*k/steps
                r = rng.uniform(.78,1.2)
                h = rng.uniform(1.65,2.7)+.56*sin(x*.61+d*.48)
                tint = rng.choice(["4c4a50","615c59","55585a","474952","565759"])
                rock(x+nx*.55,d+nd*.55,r,h,tint,2 if k%2 else 1)
                if k==0:
                    # The narrow central outcrop has a path on both sides.
                    # Keep its tall stones inside the ridge at each bend.
                    inset, radius = (.72, .74) if ring is needle else (1.48, 1.46)
                    rock(x+nx*inset,d+nd*inset,radius,h*1.34,"41434c",2)
                for _ in range(3):
                    u,v = rng.uniform(-.96,-.27),rng.uniform(-.5,.5)
                    size = rng.uniform(.08,.32)
                    rock(x+nx*u+nd*v,d+nd*u-nx*v,size,size*.94,rng.choice(["6f6c68","635d56","75644e"]))
            if len(stone.vertices)>9000:
                stone.build(1, height)
                stone = Part()

    # Distinct landmarks at the split, the upper shelf and the far hollow.
    for x,d in [(2,13.6),(-14.5,17),(-15.3,25.4),(-21,32),(-3.6,21.7),(5.4,35)]:
        for i in range(7):
            a,b=x+.58*cos(i*2.4),d+.48*sin(i*2.4)
            h=height(a,b)
            stone.tube((a,h-.1,-b),(a+.32*cos(i),h+1.1+.26*i,-b+.2*sin(i)),.29,.018,"659390" if i%2 else "618084",5)
    # Thin exposed bands of shale mark the climb out of the basin.
    for x,d,angle in [(-11,12,.15),(-12.1,12.4,.25),(-13.3,12.2,-.16),
                      (-14.4,12.5,-.27),(-1.8,20.8,1.5),(-2,21.9,1.24),
                      (-2.5,23.2,1.74),(-3,24.4,1.6),(0,29.8,1.3),(0,30.8,1.6)]:
        for i in range(4):
            t = i*.57-1.1
            a,b=x+t*sin(angle)+rng.uniform(-.14,.14),d+t*cos(angle)+rng.uniform(-.14,.14)
            stone.gem((a,height(a,b)+.005,-b),(.42,.08,.36),rng.choice(["8b7863","645e56","847362"]),1,fracture)
    stone.build(1, height)

    for i,(x,d) in enumerate([(2.35,5.4),(4.7,10.8),(-3.5,10.3),(-11.5,12.7),
                              (-21.7,16),(-16,21.6),(-1.1,20.4),(-6.4,26),
                              (-21.6,27.5),(-13.7,34.3),(4.8,29.7),(-1.65,34.3)]):
        light = Part()
        torch(light,x,-d)
        light.tube((x,-.15,-d),(x,.96,-d),.085,.065,"523626",6)
        light.vertices = [(u,v,w+height(x,d)) for u,v,w in light.vertices]
        light.build(2+i, height)
    save("cavern_0002")
