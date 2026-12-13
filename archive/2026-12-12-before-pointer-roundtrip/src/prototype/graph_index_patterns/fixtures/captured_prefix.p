nat_type:=@{zero:*;succ:*->*;};
box:=\a_type:@=>@\n:nat_type=>{tagged:(k:nat_type)->a_type->* (nat_type.succ k);empty:* nat_type.zero;};
f:=\a_type:@=>\k:nat_type=>\x:box a_type (nat_type.succ k)=>x @(n self=>nat_type) @tagged j value=>j @empty=>nat_type.zero;
graph:=@f;
witness:=\a_type:@=>\k:nat_type=>\value:a_type=>graph.case0 a_type k value;
witness::(a_type:@)->(k:nat_type)->(value:a_type)->graph a_type k ((box a_type).tagged k value) k;
main:=witness nat_type nat_type.zero nat_type.zero;
