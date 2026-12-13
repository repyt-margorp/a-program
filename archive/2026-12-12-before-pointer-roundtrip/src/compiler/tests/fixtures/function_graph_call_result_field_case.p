Bool:=@{false:*;true:*;};Box:=@{box:Bool->*;};
helper:=\x:Bool=>Box.box x;
f:=\x:Bool=>{b:=helper x;b @(s=>Bool) @box v=>v;};
G:=@f;
w:=\x:Bool=>G.case0 x x ((@helper).case0 x);
w::(x:Bool)->G x (#EXTRACT(f x));
