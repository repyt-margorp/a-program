Bool:=@{false:*;true:*;};
f:=\g:Bool->Bool=>\x:Bool=>{b:=g x;b @(s=>Bool) @false=>Bool.true @true=>Bool.false;};
G:=@f;
w:=\g:Bool->Bool=>\x:Bool=>\p:(@g) x Bool.false=>G.case0 g x p;
w::(g:Bool->Bool)->(x:Bool)->(@g) x Bool.false->G g x Bool.true;
