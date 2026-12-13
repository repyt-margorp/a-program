list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
indexed := \a_type:@=>@\value:list_type a_type=>{
	make:(xs:list_type a_type)->* xs;
};
use := \a_type:@=>\xs:list_type a_type=>\item:indexed a_type xs=>item
	@(values self=>(ys:list_type a_type)->list_type a_type)
	@make values=>(\ys:list_type a_type=>ys);
use :: (a_type:@)->(xs:list_type a_type)->indexed a_type xs->(ys:list_type a_type)->list_type a_type;
