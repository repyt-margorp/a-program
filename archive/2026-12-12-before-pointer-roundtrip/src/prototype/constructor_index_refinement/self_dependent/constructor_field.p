nat_type := @{ zero:*; succ:*->*; };
indexed := @\n:nat_type=>{ zero:* nat_type.zero; step:(k:nat_type)->* (nat_type.succ k); };
graph := \k:nat_type=>@\d:indexed (nat_type.succ k)=>{ step:* (indexed.step k); };
witness := \k:nat_type=>\d:indexed (nat_type.succ k)=>d @(n self=>graph k self) @step j=>(graph j).step;
witness :: (k:nat_type)->(d:indexed (nat_type.succ k))->graph k d;
