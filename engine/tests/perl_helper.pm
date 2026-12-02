package Store::Model::Item;

sub load {
    my ($class, $id) = @_;
    return bless { id => $id }, $class;
}
