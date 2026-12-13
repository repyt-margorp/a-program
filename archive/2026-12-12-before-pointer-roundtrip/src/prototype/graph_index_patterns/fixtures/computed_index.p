nat_type:=@{zero:*;succ:*->*;};
tag:=@\n:nat_type=>{tagged:(k:nat_type)->* (nat_type.succ k);empty:* nat_type.zero;};
f:=\k:nat_type=>\x:tag ((\j:nat_type=>nat_type.succ j) k)=>x @(n self=>nat_type) @tagged j=>j @empty=>nat_type.zero;
graph:=@f;
witness:=\k:nat_type=>graph.case0 k;
witness::(k:nat_type)->graph k (tag.tagged k) k;
main:=witness nat_type.zero;
