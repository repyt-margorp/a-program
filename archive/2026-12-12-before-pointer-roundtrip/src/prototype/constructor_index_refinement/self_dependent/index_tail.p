bool_type := @{ false:*; true:*; };
indexed := @\b:bool_type=>@\v:bool_type=>{
	off:(x:bool_type)->* bool_type.false x;
	on:(x:bool_type)->* bool_type.true x;
};
graph := @\v:bool_type=>@\d:indexed bool_type.false v=>{ off:(x:bool_type)->* x (indexed.off x); };
witness := \v:bool_type=>\d:indexed bool_type.false v=>d @(b value self=>graph value self) @off x=>graph.off x;
witness :: (v:bool_type)->(d:indexed bool_type.false v)->graph v d;
