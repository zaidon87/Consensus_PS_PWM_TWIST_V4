function verify_inputs()
% Check original feeder table and local model files without modifying them.
root = fileparts(mfilename('fullpath'));
files = {'feeder_current.mat','twist_parameters.m', ...
 'param_phase_circuit4_20260216.m','MMC_phase_hackathon_circuit4_HAAS_Consensus1.slx'};
for k=1:numel(files)
    assert(isfile(fullfile(root,files{k})), 'Missing %s',files{k});
end
s=load(fullfile(root,'feeder_current.mat'),'feeder_current_tab');
assert(isequal(size(s.feeder_current_tab),[14 3]));
assert(all(isfinite(s.feeder_current_tab(:))));
fprintf('Local model input files present; original feeder table 14 x 3.\n');
% This is not a Simulink compile or switched simulation test.
end
