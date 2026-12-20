"""Capture V16 in the active UE5.9 research studio, without level saves."""
from forge import *
import sys
mode=sys.argv[1]
count=int(sys.argv[2])
warm=int(sys.argv[3])
assert (mode,count,warm) in [('grey',1,396),('color',360,396)]
out=D/('final_'+mode)
out.mkdir(exist_ok=True)
asset=base+'NS_Scratch_V16_GPU_DenseContinuum'
py(f"""
import unreal as u
def capture():
    w=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
    assert 'L_SonatFlow_ResearchStudio_P25' in w.get_path_name()
    assert u.SystemLibrary.get_engine_version().startswith('5.9.')
    e=u.get_editor_subsystem(u.EditorActorSubsystem)
    actors=[]
    previous=e.get_selected_level_actors()
    rt=None
    batching="fx.Niagara.Batcher.TickFlush.MaxQueuedFrames"
    before=u.SystemLibrary.get_console_variable_int_value(batching)
    print('V16 queue',before)
    try:
        u.SystemLibrary.execute_console_command(w,batching+' 1')
        for cls in [u.NiagaraActor,u.SceneCapture2D]:
            actors.append(e.spawn_actor_from_class(cls,u.Vector(0,0,0),transient=True))
        a,cam=actors
        nc=a.niagara_component
        a.set_actor_location(u.Vector(0,0,0),False,False)
        nc.set_force_solo(True)
        nc.set_cast_shadow(True)
        nc.set_asset(u.load_asset('{asset}'))
        nc.set_variable_float('User.ColorMode',{0.0 if mode=='grey' else 2.0})
        if '{mode}'!='grey':
            u.NiagaraFunctionLibrary.set_texture_object(nc,'User.ColorTexture',u.load_asset('{tex}'))
        nc.activate(True)
        nc.set_component_tick_enabled(False)
        c=cam.get_component_by_class(u.SceneCaptureComponent2D)
        c.capture_every_frame=False
        c.capture_on_movement=False
        c.capture_source=u.SceneCaptureSource.SCS_FINAL_COLOR_LDR
        c.primitive_render_mode=u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST
        c.show_only_component(nc)
        c.fov_angle=40.
        pp=c.post_process_settings
        for k,val in dict(auto_exposure_method=u.AutoExposureMethod.AEM_MANUAL,auto_exposure_bias=-1.25,auto_exposure_apply_physical_camera_exposure=False,bloom_intensity=0.,vignette_intensity=0.,motion_blur_amount=0.,film_grain_intensity=0.).items():
            pp.set_editor_property('override_'+k,True)
            pp.set_editor_property(k,val)
        c.post_process_settings=pp
        c.post_process_blend_weight=1.
        c.show_flag_settings=[u.EngineShowFlagsSetting(show_flag_name=k,enabled=False) for k in ['Fog','Atmosphere','MotionBlur','TemporalAA','Bloom','LensFlares']]
        rt=u.RenderingLibrary.create_render_target2d(w,810,1080,u.TextureRenderTargetFormat.RTF_RGBA8)
        c.texture_target=rt
        cam.set_actor_location_and_rotation(u.Vector(0,0,423),u.Rotator(pitch=-90,yaw=-90),False,False)
        def take(name):
            c.capture_scene()
            u.RenderingLibrary.export_render_target(w,rt,'{out.as_posix()}',name+'.png')
        print('shadow',nc.cast_shadow,'force_solo',nc.get_force_solo())
        yield
        for i in range({warm}):
            nc.advance_simulation(1,1/60)
            if i%4==3: yield
        for i in range({count}):
            nc.advance_simulation(1,1/60)
            yield
            take('frame_%04d'%i)
            if i==0:
                cam.set_actor_location_and_rotation(u.Vector(0,-534,192),u.Rotator(pitch=-17,yaw=90),False,False)
                take('side')
                cam.set_actor_location_and_rotation(u.Vector(0,0,423),u.Rotator(pitch=-90,yaw=-90),False,False)
        if {count}>1:
            params=u.NiagaraSimCacheCreateParameters()
            params.attribute_capture_mode=u.NiagaraSimCacheAttributeCaptureMode.EXPLICIT_ATTRIBUTES
            params.explicit_capture_attributes=['System.Age','Serenity_CurlVeils.Particles.Age','Serenity_CurlVeils.Particles.Color']
            lib=u.NiagaraSimCacheFunctionLibrary
            cache=lib.capture_niagara_sim_cache_immediate(lib.create_niagara_sim_cache(w),params,nc,False,1/60)
            if cache and cache.is_cache_valid():
                ages=cache.read_float_attribute('Age','Serenity_CurlVeils',0)
                fades=cache.read_color_attribute('Color','Serenity_CurlVeils',0)
                samples=[(round(ages[j],4),round(fades[j].a,4)) for j in range(0,min(len(ages),len(fades)),401)]
                print('V16 cache',len(ages),len(fades),samples[:10])
                import json
                with open('{out.as_posix()}/samples.json','w') as fp:
                    json.dump(dict(instances=len(ages),colors=len(fades),samples=samples),fp)
    finally:
        u.SystemLibrary.execute_console_command(w,batching+' '+str(before))
        for obj in reversed(actors):
            e.destroy_actor(obj)
        if rt: u.RenderingLibrary.release_render_target2d(rt)
        e.set_selected_level_actors(previous)
def schedule(gen):
    def step(delta):
        try: next(gen)
        except StopIteration:
            u.unregister_slate_post_tick_callback(h)
            print('V16 end')
        except:
            u.unregister_slate_post_tick_callback(h)
            raise
    h=u.register_slate_post_tick_callback(step)
schedule(capture())
""")
