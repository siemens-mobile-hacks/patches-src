use strict;
use warnings;
use DspAsm qw(expand_teak_constants);

# harness.asm through the C preprocessor and the TEAK_ constants of the bsp into a C array
my ($in, $out, $name) = @ARGV;
my $src = `gcc -E -P -x assembler-with-cpp $in`;
die "cpp failed\n" if $?;
$src =~ s{\b(TEAK_[A-Z0-9_]+)\b}{'0x' . expand_teak_constants('pmb8875', $1)}ge;
open my $asm, '>', "$out.asm" or die;
print $asm $src;
close $asm;
system('teak-assembler', "$out.asm", "$out.bin") == 0 or die "teak-assembler failed\n";
my $image = do { open my $bin, '<:raw', "$out.bin" or die; local $/; <$bin> };
open my $c, '>', $out or die;
print $c "static const uint8_t $name\[] = { ", join(', ', unpack('C*', $image)), " };\n";
