nat_type:=@{zero:*;succ:*->*;};
tag:=@\n:nat_type=>{tagged:(k:nat_type)->* (nat_type.succ k);empty:* nat_type.zero;};
f:=\k:nat_type=>\x:tag (nat_type.succ k)=>\y:tag (nat_type.succ k)=>x @(n self=>nat_type) @tagged j=>j @empty=>nat_type.zero;
graph:=@f;
witness:=\k:nat_type=>\y:tag (nat_type.succ k)=>graph.case0 k y;
witness::(k:nat_type)->(y:tag (nat_type.succ k))->graph k (tag.tagged k) y k;
main:=witness nat_type.zero (tag.tagged nat_type.zero);
