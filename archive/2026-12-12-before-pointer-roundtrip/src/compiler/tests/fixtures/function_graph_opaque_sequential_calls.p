Bool:=@{false:*;true:*;};Pair:=@{pair:Bool->Bool->*;};
f:=\g:Bool->Bool=>\h:Bool->Bool=>\x:Bool=>{first:=g x;second:=h first;Pair.pair first second;};
G:=@f;
w:=\g:Bool->Bool=>\h:Bool->Bool=>\x:Bool=>G.case0 g h x (#EXTRACT(g x)) ((@g).call x) (#EXTRACT(h (#EXTRACT(g x)))) ((@h).call (#EXTRACT(g x)));
w::(g:Bool->Bool)->(h:Bool->Bool)->(x:Bool)->G g h x (#EXTRACT(f g h x));
