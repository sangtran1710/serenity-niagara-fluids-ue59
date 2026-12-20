"""One asynchronous UE 5.9 studio capture. Wait for the completion marker."""
import sys
from forge import D, base, py, tex

mode = sys.argv[1]
assert mode in ('grey','color','probe')
out = D/'V18'/mode
out.mkdir(exist_ok=True, parents=True)
count = 360 if mode=='color' else 1
warm = 390
(out/'complete.txt').unlink(missing_ok=True)
asset = base+'NS_Scratch_V18_FoldedCurrents'
py(f"""
import unreal as u
def studio():
    import json
    w=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
    assert 'L_SonatFlow_ResearchStudio_P25' in w.get_path_name()
    assert u.SystemLibrary.get_engine_version().startswith('5.9.')
    e=u.get_editor_subsystem(u.EditorActorSubsystem)
    actors=[]
    targets=[]
    previous=e.get_selected_level_actors()
    folder='{out.as_posix()}'
    settings=[('fx.Niagara.Batcher.TickFlush.MaxQueuedFrames',1),('r.AntiAliasingMethod',2)]
    saved=[(k,u.SystemLibrary.get_console_variable_int_value(k)) for k,v in settings]
    def spawn(cls,xyz=(0,0,0),pitch=0,yaw=0):
        obj=e.spawn_actor_from_class(cls,u.Vector(*xyz),transient=True)
        actors.append(obj)
        obj.set_actor_location_and_rotation(u.Vector(*xyz),u.Rotator(pitch=pitch,yaw=yaw),False,False)
        return obj
    def camera(xyz,pitch,yaw):
        cam=spawn(u.SceneCapture2D,xyz,pitch,yaw)
        c=cam.get_component_by_class(u.SceneCaptureComponent2D)
        c.capture_every_frame=False
        c.capture_on_movement=False
        c.always_persist_rendering_state=True
        c.capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR
        c.primitive_render_mode=u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST
        c.show_only_component(nc)
        c.fov_angle=40.
        pp=c.post_process_settings
        for k,val in dict(auto_exposure_method=u.AutoExposureMethod.AEM_MANUAL,auto_exposure_bias=-.4,auto_exposure_apply_physical_camera_exposure=False,bloom_intensity=0.,vignette_intensity=0.,motion_blur_amount=0.,film_grain_intensity=0.).items():
            pp.set_editor_property('override_'+k,True)
            pp.set_editor_property(k,val)
        c.post_process_settings=pp
        c.post_process_blend_weight=1.
        c.show_flag_settings=[u.EngineShowFlagsSetting(show_flag_name=k,enabled=k in ('TemporalAA','AntiAliasing')) for k in ['Fog','Atmosphere','MotionBlur','Bloom','LensFlares','AntiAliasing','TemporalAA']]
        rt=u.RenderingLibrary.create_render_target2d(w,810,1080,u.TextureRenderTargetFormat.RTF_RGBA8)
        targets.append(rt)
        c.texture_target=rt
        return c
    def take(c,name):
        c.capture_scene()
        u.RenderingLibrary.export_render_target(w,c.texture_target,folder,name+'.png')
    def cache_probe(name):
        params=u.NiagaraSimCacheCreateParameters()
        params.attribute_capture_mode=u.NiagaraSimCacheAttributeCaptureMode.EXPLICIT_ATTRIBUTES
        params.explicit_capture_attributes=['System.Age']+['Serenity_CurlVeils.Particles.'+k for k in ['Position','Age','Color','Lifetime','Velocity','SpriteSize']]
        lib=u.NiagaraSimCacheFunctionLibrary
        cache=lib.capture_niagara_sim_cache_immediate(lib.create_niagara_sim_cache(w),params,nc,False,1/60)
        if not cache or not cache.is_cache_valid():
            print('V18 invalid SimCache')
            return
        args=('Serenity_CurlVeils',0)
        ages=cache.read_float_attribute('Age',*args)
        life=cache.read_float_attribute('Lifetime',*args)
        colors=cache.read_color_attribute('Color',*args)
        pos=cache.read_position_attribute('Position',args[0],True,0)
        vel=cache.read_vector_attribute('Velocity',*args)
        size=cache.read_vector2_attribute('SpriteSize',*args)
        print('V18 SimCache',len(ages),len(life),len(pos),len(vel),len(colors),len(size))
        entries=[]
        for j in range(0,min(map(len,[ages,life,colors,pos,vel,size])),23):
            p=pos[j]
            v=vel[j]
            entries.append([round(x,4) for x in (ages[j],life[j],p.x,p.y,p.z,v.z,colors[j].a,size[j].x)])
        with open(folder+'/'+name+'.json','w') as f:
            json.dump(dict(instances=len(ages),bed=sum(a>100 for a in life),samples=entries),f)
    try:
        for k,v in settings: u.SystemLibrary.execute_console_command(w,k+' '+str(v))
        for pitch,yaw,power in [(-47,117,1.28),(-32,-95,1.06)]:
            fill=spawn(u.DirectionalLight,(0,0,400),pitch,yaw).light_component
            fill.set_mobility(u.ComponentMobility.MOVABLE)
            fill.set_cast_shadows(False)
            fill.set_intensity(power)
        a=spawn(u.NiagaraActor)
        nc=a.niagara_component
        nc.set_force_solo(True)
        nc.set_cast_shadow(True)
        nc.set_asset(u.load_asset('{asset}'))
        nc.set_variable_float('User.ColorMode',{0.0 if mode=='grey' else 2.0})
        if '{mode}'!='grey':
            u.NiagaraFunctionLibrary.set_texture_object(nc,'User.ColorTexture',u.load_asset('{tex}'))
        nc.activate(True)
        nc.set_component_tick_enabled(False)
        front=camera((0,0,423),-90,-90)
        side=camera((0,-534,148),-11,90)
        print('V18 shadow',nc.cast_shadow,'persist',front.always_persist_rendering_state)
        yield
        for i in range({warm}):
            nc.advance_simulation(1,1/60)
            if i>={warm}-14:
                yield
                front.capture_scene()
                side.capture_scene()
            elif i%7==6: yield
        for i in range({count}):
            nc.advance_simulation(1,1/60)
            yield
            take(front,'frame_%04d'%i)
            if i==0: take(side,'side')
            if i in (119,239): cache_probe('cache_%04d'%i)
        cache_probe('cache')
        with open(folder+'/complete.txt','w') as f: f.write('frames='+str({count}))
    finally:
        for k,v in saved: u.SystemLibrary.execute_console_command(w,k+' '+str(v))
        for obj in reversed(actors): e.destroy_actor(obj)
        for rt in targets: u.RenderingLibrary.release_render_target2d(rt)
        e.set_selected_level_actors(previous)
def schedule(gen):
    def step(delta):
        try: next(gen)
        except StopIteration:
            u.unregister_slate_post_tick_callback(h)
            print('V18 end {mode}')
        except:
            u.unregister_slate_post_tick_callback(h)
            raise
    h=u.register_slate_post_tick_callback(step)
schedule(studio())
""")
