Bool:=@{false:*;true:*;};Pair:=@{pair:Bool->Bool->*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>{first:=helper x; second:=helper x; Pair.pair first second;};
G:=@f;
w:=\x:Bool=>G.case0 x x ((@helper).case0 x) x ((@helper).case0 x);
w::(x:Bool)->G x (#EXTRACT(f x));
