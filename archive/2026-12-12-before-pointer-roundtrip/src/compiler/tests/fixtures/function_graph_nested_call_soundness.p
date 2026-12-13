Bool:=@{false:*;true:*;};
helper:=\x:Bool=>x;
f:=\x:Bool=>helper (helper x);
G:=@f;
helper_sound:=\x:Bool=>\r:Bool=>\p:(@helper) x r=>p @(i j self=>i==j) @case0 i=>#Act i;
w:=\x:Bool=>\r:Bool=>\p:G x r=>p @(i j self=>(#EXTRACT(f i))==j)
 @case0 i mid firstProof j lastProof=>
 (firstProof @(a b self=>(t:(@helper) b j)->a==j)
 @case0 a=>(\t:(@helper) a j=>helper_sound a j t)) lastProof;
w::(x:Bool)->(r:Bool)->G x r->(#EXTRACT(f x))==r;
