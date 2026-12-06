% Reference values for the on-target self-test (firmware console key v).
% Evaluates the ORIGINAL MATLAB function extracted from the Simulink model
% (extracted/hb_sm_local_ctrl_neighbor.m) on the inputs hard-coded in
% src/main.cpp, print_selftest(). Inputs are rounded to single precision
% first, as on the microcontroller; the function itself computes in double.
%
% Run from this folder:  matlab -batch "on_target_vectors"
% Output: ../validation_results/on_target_matlab.csv
addpath(fullfile(fileparts(mfilename('fullpath')), 'extracted'));
% m_arm, i_arm, vc_self, vc_prev, vc_next
V = [0.5    1.0    9.0    9.5    9.5
     0.5    1.0    9.5    9.5    9.5
     0.5   -1.0    9.0    9.5    9.5
     0.999 -1.648  0.391  9.573  0.313
     0.3    0.25   9.2    9.8    9.9
     0.7   -0.4   10.4    9.6    9.9
     0.5    2.0    9.45   9.5    9.5
     0.25   0.05   8.0    9.0   10.5
     0.9   10.0    0.0   20.0   20.0
     0.1  -10.0    0.0   20.0   20.0
     0.62   0.8    9.71   9.48   9.53
     0.41  -2.5    9.3    9.9    9.2];
V = double(single(V));
out = fullfile(fileparts(mfilename('fullpath')), '..', 'validation_results', ...
               'on_target_matlab.csv');
fid = fopen(out, 'w');
fprintf(fid, 'index,m_arm,i_arm,vc_self,vc_prev,vc_next,matlab_duty\n');
for k = 1:size(V, 1)
    d = hb_sm_local_ctrl_neighbor(1, V(k,1), V(k,2), V(k,3), V(k,4), V(k,5), 10);
    fprintf(fid, '%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.15f\n', k - 1, V(k,:), d);
    fprintf('%2d  %.15f\n', k - 1, d);
end
fclose(fid);
