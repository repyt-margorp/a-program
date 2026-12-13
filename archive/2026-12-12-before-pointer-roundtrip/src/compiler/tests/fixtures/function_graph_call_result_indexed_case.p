Point:=@\A:@=>@\x:A=>{point:(B:@)->(y:B)->* B y;};
helper:=\A:@=>\x:A=>Point.point A x;
f:=\A:@=>\x:A=>{p:=helper A x;p @(B y self=>B) @point B y=>y;};
G:=@f;
w:=\A:@=>\x:A=>G.case0 A x ((@helper).case0 A x);
w::(A:@)->(x:A)->G A x (#EXTRACT(f A x));
