Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>{b:=helper x;b @(s=>Bool) @false=>Bool.true @true=>Bool.false;};
G:=@f;
w:=\x:Bool=>x @(s=>G s (#EXTRACT(f s))) @false=>G.case0 Bool.false ((@helper).case0 Bool.false) @true=>G.case1 Bool.true ((@helper).case0 Bool.true);
w::(x:Bool)->G x (#EXTRACT(f x));
