<?php

declare(strict_types=1);

require __DIR__.'/bootstrap.php';

$cases = [];
foreach (['operations', 'protocol', 'results', 'paths', 'timeout'] as $group) {
    $groupCases = (static fn (string $path): array => require $path)(__DIR__.'/cases/'.$group.'.php');
    foreach ($groupCases as $name => $case) {
        check(! array_key_exists($name, $cases), 'Duplicate test name: '.$name);
        $cases[$name] = $case;
    }
}

runTests($cases);
