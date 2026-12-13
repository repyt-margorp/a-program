Bool:=@{false:*;true:*;};
f:=\g:Bool->Bool=>\h:Bool->Bool=>\x:Bool=>g (h x);
G:=@f;
w:=\g:Bool->Bool=>\h:Bool->Bool=>\x:Bool=>G.case0 g h x (#EXTRACT(h x)) ((@h).call x) (#EXTRACT(g (#EXTRACT(h x)))) ((@g).call (#EXTRACT(h x)));
w::(g:Bool->Bool)->(h:Bool->Bool)->(x:Bool)->G g h x (#EXTRACT(f g h x));
