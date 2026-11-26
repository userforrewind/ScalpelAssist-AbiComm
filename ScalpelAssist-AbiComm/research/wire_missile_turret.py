from pathlib import Path
p=Path('src/main.cpp');s=p.read_text(encoding='utf-8')
a=s.index('            if(selected_!=selected) {',s.index('class PreaimRuntime'))
b=s.index('            if(!solution)',a)
block=s[a:b].replace('            const auto solution=scalpel::preaim_solve','            solution=scalpel::preaim_solve')
s=s[:a]+'''            std::optional<scalpel::PreaimSolution> solution;
            if(guided) {
                // Follow the existing missile calculator's final point. This is
                // only a turret consumer; it never feeds back into guidance.
                const auto point=missile_guide && missile_guide->target==selected?missile_guide->aim:aim;
                const auto delta=point-view.position;
                const auto length=delta.norm();
                if(!delta.finite() || length<0.1) {status("invalid_missile_aim");return;}
                solution=scalpel::PreaimSolution{delta*(1/length),missile_guide?missile_guide->time_to_go:0,point,0};
            } else {
'''+block+'''            }
'''+s[b:]
s=s.replace('                    <<" origin=optics_approximate projectile_writes=0\\n";', '                    <<" mode="<<(guided?missile_guide?"missile_calculated_point":"missile_target_preview":"ballistic_prefire")\n                    <<" origin=optics_approximate projectile_writes=0\\n";')
s=s.replace('if(!shells && !bullets && shell_controller)','if(!shells && !bullets && !missiles && shell_controller)')
s=s.replace('else if((shells || bullets) && !shell_controller)','else if((shells || bullets || missiles) && !shell_controller)')
s=s.replace('shell_controller->set_types(shells,bullets);','shell_controller->set_types(shells,bullets,missiles);')
old='''            if(shell_controller) shell_controller->tick(memory,base,world,camera_object,actor,
                projectile_target,ordinary_projectiles);
'''
assert old in s;s=s.replace(old,'')
needle='''            std::cout<<std::fixed<<std::setprecision(6)<<elapsed;'''
assert needle in s;s=s.replace(needle,'''            if(shell_controller) shell_controller->tick(memory,base,world,camera_object,actor,
                projectile_target,ordinary_projectiles,guide?guide->turret_telemetry(projectile_target):std::nullopt);
'''+needle,1)
p.write_text(s,encoding='utf-8')
