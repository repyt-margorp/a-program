Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>helper (x @false=>Bool.true @true=>Bool.false);
G:=@f;
helper_sound:=\a:Bool=>\b:Bool=>\p:(@helper) a b=>p @(i j self=>i==j) @case0 i=>#Act i;
w:=\x:Bool=>\r:Bool=>\p:G x r=>p @(i j self=>(#EXTRACT(f i))==j) @case0 r t=>helper_sound Bool.true r t @case1 r t=>helper_sound Bool.false r t;
w::(x:Bool)->(r:Bool)->G x r->(#EXTRACT(f x))==r;
