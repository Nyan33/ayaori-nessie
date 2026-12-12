# SPDX-License-Identifier: GPL-3.0-only
"""Ayaori console parts. Blender 4.3 / Cycles; model on a 1200 x 520 datum."""
import bpy, math, sys, os, argparse
from pathlib import Path
from mathutils import Vector
from math import pi, sin, cos, radians

parser=argparse.ArgumentParser()
parser.add_argument('--out',type=Path,required=True)
parser.add_argument('--samples',type=int,default=32)
parser.add_argument('--size',type=int,default=1500)
parser.add_argument('--view',choices=['both','face','studio','source'],default='both')
args=parser.parse_args(sys.argv[sys.argv.index('--')+1:])
args.out=args.out.resolve()
args.out.mkdir(parents=True,exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
sc=bpy.context.scene
sc.render.engine='CYCLES'
sc.render.use_stamp_filename=False  # Never include the local .blend path in render metadata.
sc.cycles.device='CPU'
sc.cycles.samples=args.samples
sc.cycles.use_denoising=False
sc.cycles.max_bounces=4
sc.cycles.sample_clamp_indirect=1.6
sc.cycles.sample_clamp_direct=8.0
sc.view_settings.exposure=-.14
sc.cycles.diffuse_bounces=3
sc.cycles.glossy_bounces=3
sc.render.image_settings.file_format='PNG'
sc.render.image_settings.color_mode='RGBA'
sc.render.image_settings.color_depth='8'
sc.render.image_settings.compression=95
sc.render.resolution_percentage=100
sc.view_settings.view_transform='AgX'
sc.view_settings.look='AgX - Medium High Contrast'
sc.world=bpy.data.worlds.new("Soft silver ceiling")
sc.world.use_nodes=True
sc.world.node_tree.nodes.get('Background').inputs[0].default_value=(.27,.31,.39,1)
sc.world.node_tree.nodes.get('Background').inputs[1].default_value=.64

def group(name):
    if name not in bpy.data.collections:
        c=bpy.data.collections.new(name)
        sc.collection.children.link(c)
    return bpy.data.collections[name]

def link(obj,part):
    group(part).objects.link(obj)
    return obj

def coord(x,y,z):
    return ((x-600)*.01,(260-y)*.01,z*.01)

def linear(rgb):
    return tuple(((int(rgb[i:i+2],16)/255+.055)/1.055)**2.4 for i in [0,2,4])+(1,)

def mat(name,rgb,rough=.4,metal=0.,grain=0.,light=0.):
    m=bpy.data.materials.new(name)
    m.diffuse_color=linear(rgb)
    m.use_nodes=True
    nodes=m.node_tree.nodes
    links=m.node_tree.links
    bs=nodes.get("Principled BSDF")
    bs.inputs['Base Color'].default_value=m.diffuse_color
    bs.inputs['Metallic'].default_value=metal
    bs.inputs['Roughness'].default_value=rough
    if grain:
        texture=nodes.new("ShaderNodeTexNoise")
        texture.inputs['Scale'].default_value=240
        texture.inputs['Detail'].default_value=2
        bump=nodes.new("ShaderNodeBump")
        bump.inputs['Strength'].default_value=grain
        bump.inputs['Distance'].default_value=.002
        links.new(texture.outputs['Fac'],bump.inputs['Height'])
        links.new(bump.outputs['Normal'],bs.inputs['Normal'])
    if light:
        bs.inputs['Emission Color'].default_value=m.diffuse_color
        bs.inputs['Emission Strength'].default_value=light
    return m

def mesh(name,verts,faces,material,part='Shell',bevel=0,smooth=False):
    data=bpy.data.meshes.new(name)
    data.from_pydata(verts,[],faces)
    data.update()
    obj=link(bpy.data.objects.new(name,data),part)
    obj.data.materials.append(material)
    if smooth:
        for poly in data.polygons: poly.use_smooth=True
    if bevel:
        b=obj.modifiers.new("Mould radius",'BEVEL')
        b.width=.01*bevel;b.segments=4;b.limit_method='ANGLE';b.harden_normals=True
        b=obj.modifiers.new('Face normals','WEIGHTED_NORMAL');b.keep_sharp=True
    return obj

def box(name,x,y,z,w,h,d,r,material,part='Shell',bevel=.8,angle=0):
    # z is the top surface. Generous plan radii, independent edge bevels.
    r=min(r,h/2-.01,w/2-.01)
    edges=[]
    for i,(dx,dy) in enumerate([(1,1),(-1,1),(-1,-1),(1,-1)]):
        for j in range(9):
            a=pi*.5*(i+j/8)
            u=dx*(w*.5-r)+r*cos(a)
            v=dy*(h*.5-r)+r*sin(a)
            edges.append((x+u*cos(angle)-v*sin(angle),y-u*sin(angle)-v*cos(angle)))
    n=len(edges)
    vs=[coord(xx,yy,zz) for zz in [z-d,z] for xx,yy in edges]
    fs=[tuple(reversed(range(n))),tuple(range(n,2*n))]
    fs.extend((i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n))
    return mesh(name,vs,fs,material,part,min(bevel,d*.45))

def lathe(name,x,y,profile,material,part='Shell',count=96,flutes=0):
    vs=[];fs=[]
    for j,(r,z) in enumerate(profile):
        for i in range(count):
            angle=2*pi*i/count
            radius=r + (flutes*(1 if i%4 in (1,2) else 0))
            vs.append(coord(x+cos(angle)*radius,y-sin(angle)*radius,z))
            if j:
                p=(j-1)*count+i;q=(j-1)*count+(i+1)%count
                fs.append((p,q,q+count,p+count))
    fs.append(tuple(reversed(range(count))))
    off=(len(profile)-1)*count
    fs.append(tuple(range(off,off+count)))
    obj=mesh(name,vs,fs,material,part,smooth=not flutes)
    for p in list(obj.data.polygons)[-2:]: p.use_smooth=False
    return obj

def disc(name,x,y,top,r,h,material,part='Shell',b=1):
    b=min(b,h*.48,r*.5)
    return lathe(name,x,y,[(r-b,top-h),(r,top-h+b),(r,top-b),(r-.25*b,top-.25*b),(r-b,top)],material,part)

def ring(name,x,y,z,r,thick,material,part='Shell',count=160):
    vs=[];fs=[]
    for i in range(count):
        u=2*pi*i/count
        for j in range(10):
            v=2*pi*j/10
            a=r+thick*cos(v)
            vs.append(coord(x+a*cos(u),y-a*sin(u),z+thick*sin(v)))
            p=i*10+j;q=((i+1)%count)*10+j
            fs.append((p,q,((i+1)%count)*10+(j+1)%10,i*10+(j+1)%10))
    return mesh(name,vs,fs,material,part,smooth=True)

fonts={}
def text(label,x,y,z,h,material,part='Lettering',font='NotoSansDisplay-Bold',spacing=1.0,width=None):
    if font not in fonts:
        file=Path(os.environ.get("NOTO_DIR","/usr/share/fonts/truetype/noto"))/(font+'.ttf')
        if not file.exists(): raise RuntimeError("Set NOTO_DIR to directory containing Noto Sans Display and Noto Sans")
        fonts[font]=bpy.data.fonts.load(str(file))
    data=bpy.data.curves.new(label,'FONT')
    data.body=label
    data.font=fonts[font];data.size=1;data.space_character=spacing
    data.align_x='CENTER';data.align_y='CENTER';data.resolution_u=5
    data.extrude=.002;data.bevel_depth=.0006;data.bevel_resolution=1
    obj=link(bpy.data.objects.new(label,data),part)
    obj.data.materials.append(material)
    bpy.context.view_layer.update()
    lo=Vector(tuple(min(p[i] for p in obj.bound_box) for i in range(3)))
    hi=Vector(tuple(max(p[i] for p in obj.bound_box) for i in range(3)))
    scale=h*.01/(hi.y-lo.y)
    sx=min(scale,width*.01/(hi.x-lo.x)) if width else scale
    obj.scale=(sx,scale,1)
    obj.location=Vector(coord(x,y,z))-Vector(((lo.x+hi.x)*sx/2,(lo.y+hi.y)*scale/2,0))
    return obj

black=mat("Graphite ABS","24262a",.38,.05,.07)
void=mat("Inside the slot","08090b",.68)
rubber=mat("Soft grip","2d2f34",.56,0,.065)
steel=mat("Anodized silver","acb4b9",.31,.78,.045)
steelDark=mat("Anodized black","42454c",.32,.68,.04)
warm=mat("Warm ink","ece8d9",.55)
red=mat("Poppy injection moulding","c41123",.31,.025,.05)
redDark=mat("Crimson skirt","720d1c",.4)
coal=mat("Studio slate","222831",.65,.12,.08)
studio="Studio values - hidden under live controls"

def screw(x,y,z):
    disc("Counterbore",x,y,z,8,1.3,void,'Fasteners')
    disc("Steel fastener",x,y,z+.7,5.9,1.3,steelDark,'Fasteners')
    for t in (0,pi/2):
        box("Recess",x,y,z+.9,7,1.7,.3,.4,void,'Fasteners',.1,t+.4)

def dial(x,y,z,scale,mark,tick,top,face,dark=False):
    part="Control "+str(x)+" : "+str(y)
    r=scale
    disc("Gasket",x,y,z+1,r*1.08,2,void,part)
    ring("Retaining rim",x,y,z+1,r*1.04,1.4,steelDark if not dark else black,part)
    disc("Shoulder",x,y,z+5,r*.98,5,black,part,2)
    lathe("Fine ribbed grip",x,y,[(r*.88,z+4),(r*.93,z+7),(r*.93,z+31),(r*.90,z+34)],
          rubber,part,192,r*.045)
    disc("Top bevel",x,y,z+36,r*.89,4,steelDark,part,1.8)
    disc("Turned cap",x,y,z+37,r*.80,3,top,part,1.2)
    for j in range(3):
        ring("Turned concentric cut",x,y,z+37,r*(.60+.044*j),.32,steelDark,part,112)
    for j in range(21):
        a=radians(-135+13.5*j)
        d=r*1.27
        box('Scale',x+d*sin(a),y-d*cos(a),z+.34,2.4 if j%5==0 else 1.65,
            9 if j%5==0 else 5,.55,.69,tick,part,.1,-a)
    a=radians(mark)
    box("Index",x+.5*r*sin(a),y-.5*r*cos(a),z+38,5.2,.67*r,1.3,2,face,studio,.45,-a)

def key(x,y,z,r,cap,play):
    part="Transport"
    disc("Key recess",x,y,z+1,r+5.5,2,void,part)
    ring("Key bezel",x,y,z+1,r+5,1.8,steelDark,part)
    disc("Key base",x,y,z+9,r,10,redDark if cap==red else black,part,3)
    lathe("Bowl cap",x,y,[(r-2,z+5),(r,z+8),(r,z+11),(r-1,z+14),(r-4,z+15),
                         (r*.76,z+14.2),(r*.48,z+13.7),(r*.32,z+13.7)],cap,part)
    if play:
        v=[coord(x+r*u,y+r*w,z+15.2) for u,w in [(-.22,.33),(.33,0),(-.22,-.33)]]
        mesh("Audition",v,[(0,1,2)],warm,part)
    else:box('Stop',x,y,z+15.3,r*.53,r*.53,.5,2,warm,part)

def slot(x,y,z,w,h,rim,edge):
    part='Cartridge well'
    box('Flared surround',x,y,z+3,w+12,h+12,4,12,rim,part,1.8)
    box('Cartridge receiver',x,y,z+5,w,h,4,8,void,part,1.4)
    box('Rear lip',x,y-h*.41,z+9,w-14,6,6,2,steelDark,part,1)
    box('Cartridge',x,y+3,z+11,w-42,h-22,7,5,black,part,2)
    box('Label recess',x,y+3,z+12,w-64,h-31,2,4,void,part,.7)
    box('Colour key',x-w/2+39,y+3,z+13,10,h-34,2,2,edge,part)
    for side in (-1,1):
        for j in range(4):
            box('Grip',x+side*(w*.5-25),y-13+j*10,z+12,6,4,3,1,rubber,part)
    for j in (-1,1):
        box('Menu',x+w*.5-55+j*4.3,y+3,z+13,3.8,14,1.6,1,warm,part,.45,-j*.74)

def light(name,position,power,size,tint):
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='DISK'
    data.size=size;data.color=tint
    o=link(bpy.data.objects.new(name,data),'Lighting');o.location=position
    o.rotation_euler=(-o.location).to_track_quat('-Z','Y').to_euler()
    return o

def camera(name,location,scale):
    cam=bpy.data.cameras.new(name);cam.type='ORTHO';cam.ortho_scale=scale
    o=link(bpy.data.objects.new(name,cam),'Cameras')
    o.location=location;o.rotation_euler=(-o.location).to_track_quat('-Z','Y').to_euler()
    return o

def finish(product):
    light("Softbox left",(-5.,3.8,8.5),965,6.6,(1,.96,.89))
    light("Right strip",(6,2,6),520,4.0,(.78,.85,1.))
    light("Front reflector",(-.3,-5,4.5),250,5.8,(.87,.93,1.))
    light("Back edge",(1,6,2.7),380,5,(.93,.89,1.))
    box("Studio floor",600,260,-82,4400,4400,8,16,coal,studio)
    hero=camera("Studio",(3.65,-11.,24.5),13.58)
    face=camera("Live panel",(0,0,18),12)
    face.rotation_euler=(0,0,0)
    # Convert lettering to meshes: the scene has no external font or file dependencies.
    deps=bpy.context.evaluated_depsgraph_get()
    for obj in list(bpy.data.objects):
        if obj.type!='FONT':continue
        model=bpy.data.meshes.new_from_object(obj.evaluated_get(deps))
        new=link(bpy.data.objects.new(obj.name+" outlines",model),obj.users_collection[0].name)
        new.matrix_world=obj.matrix_world.copy()
        bpy.data.objects.remove(obj,do_unlink=True)
    for data in list(bpy.data.curves):
        if not data.users:bpy.data.curves.remove(data)
    for data in list(bpy.data.fonts):
        if data.filepath!='<builtin>': bpy.data.fonts.remove(data,do_unlink=True)
    sc.camera=hero;sc.render.film_transparent=False
    sc.render.resolution_x=args.size;sc.render.resolution_y=round(args.size*.616)
    sc.render.filepath="//"+product+"-studio.png"
    bpy.ops.wm.save_as_mainfile(filepath=str(args.out/(product+".blend")),compress=True)
    if args.view in ['both','studio']:
        sc.render.filepath=str(args.out/(product+"-studio.png"))
        bpy.ops.render.render(write_still=True)
    if args.view in ['both','face']:
        group(studio).hide_render=True
        sc.camera=face;sc.render.film_transparent=True
        sc.render.resolution_x=min(args.size,1440)
        sc.render.resolution_y=round(sc.render.resolution_x*520/1200)
        sc.render.filepath=str(args.out/"chassis.png")
        bpy.ops.render.render(write_still=True)
        sc.render.image_settings.file_format='JPEG'
        sc.render.image_settings.color_mode='RGB'
        sc.render.image_settings.quality=93
        bpy.data.images["Render Result"].save_render(str(args.out/"chassis.jpg"),scene=sc)
