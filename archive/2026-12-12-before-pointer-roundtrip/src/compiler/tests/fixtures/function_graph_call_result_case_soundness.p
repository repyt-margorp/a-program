Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
negate:=\b:Bool=>b @(s=>Bool) @false=>Bool.true @true=>Bool.false;
f:=\x:Bool=>{b:=helper x;b @(s=>Bool) @false=>Bool.true @true=>Bool.false;};
G:=@f;
helper_sound:=\x:Bool=>\r:Bool=>\p:(@helper) x r=>p @(a b self=>(#EXTRACT(f a))==(#EXTRACT(negate b))) @case0 a=>#Act (#EXTRACT(f a));
w:=\x:Bool=>\r:Bool=>\p:G x r=>p @(i j self=>(#EXTRACT(f i))==j) @case0 i t=>helper_sound i Bool.false t @case1 i t=>helper_sound i Bool.true t;
w::(x:Bool)->(r:Bool)->G x r->(#EXTRACT(f x))==r;
