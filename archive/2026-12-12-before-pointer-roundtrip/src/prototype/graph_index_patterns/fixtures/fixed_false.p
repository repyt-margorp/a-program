bool_type:=@{false:*;true:*;};
tag:=@\b:bool_type=>{off:* bool_type.false;on:* bool_type.true;};
f:=\x:tag bool_type.false=>x @(b self=>bool_type) @off=>bool_type.false @on=>bool_type.true;
graph:=@f;
witness:=graph.case0;
witness::graph tag.off bool_type.false;
sound:=\x:tag bool_type.false=>\r:bool_type=>\p:graph x r=>p @(i j self=>(#EXTRACT(f i))==j) @case0=>#Act bool_type.false;
sound::(x:tag bool_type.false)->(r:bool_type)->graph x r->(#EXTRACT(f x))==r;
main:=sound tag.off bool_type.false witness;
