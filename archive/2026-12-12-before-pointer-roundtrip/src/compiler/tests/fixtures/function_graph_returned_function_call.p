Bool:=@{false:*;true:*;};
producer:=\g:Bool->Bool=>g;
f:=\g:Bool->Bool=>\x:Bool=>(producer g) x;
G:=@f;
w:=\g:Bool->Bool=>\x:Bool=>G.case0 g x g ((@producer).case0 g) (#EXTRACT(g x)) ((@g).call x);
w::(g:Bool->Bool)->(x:Bool)->G g x (#EXTRACT(f g x));
